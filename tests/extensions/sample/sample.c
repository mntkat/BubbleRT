/* sample.c - a FizzleRT native extension in plain C, used by the tests.
 *
 * It registers two classes:
 *   SampleCounter (RefCounted): a value with methods, a property, a signal, constants, static and
 *                         vararg methods, arrays and dictionaries, and calls into other objects.
 *   SampleTally (Object): a plain object, freed by hand.
 * and, at the script level, an engine singleton "SampleService" (a Counter).
 *
 * Built twice: as is, and with SAMPLE_PREFIX="Pkg" (PkgSampleCounter, PkgSampleTally, PkgSampleService)
 * for a test app package, so both can be loaded at once.
 */
#include "fizzlert_extension.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifndef SAMPLE_PREFIX
#define SAMPLE_PREFIX ""
#endif

#define COUNTER SAMPLE_PREFIX "SampleCounter"
#define TALLY SAMPLE_PREFIX "SampleTally"
#define SERVICE SAMPLE_PREFIX "SampleService"
#define MAX_VALUE 100

/* ------------------------------------------------------------------ the engine's functions */

static FZLibraryPtr library;
static FZInterfacePrintError print_error;
static FZInterfaceVariantNew variant_new;
static FZInterfaceVariantDestroy variant_destroy;
static FZInterfaceVariantGetType variant_get_type;
static FZInterfaceVariantSetInt variant_set_int;
static FZInterfaceVariantSetFloat variant_set_float;
static FZInterfaceVariantSetString variant_set_string;
static FZInterfaceVariantSetObject variant_set_object;
static FZInterfaceVariantSetArray variant_set_array;
static FZInterfaceVariantSetDictionary variant_set_dictionary;
static FZInterfaceVariantAsInt variant_as_int;
static FZInterfaceVariantAsFloat variant_as_float;
static FZInterfaceVariantAsString variant_as_string;
static FZInterfaceVariantAsObject variant_as_object;
static FZInterfaceArrayAppend array_append;
static FZInterfaceDictionarySize dictionary_size;
static FZInterfaceDictionarySet dictionary_set;
static FZInterfaceObjectGetClassName object_get_class_name;
static FZInterfaceObjectCall object_call;
static FZInterfaceObjectEmitSignal object_emit_signal;
static FZInterfaceObjectGetExtensionInstance object_get_extension_instance;
static FZInterfaceRefReference ref_reference;
static FZInterfaceRefUnreference ref_unreference;
static FZInterfaceClassdbInstantiate classdb_instantiate;
static FZInterfaceClassdbRegisterClass classdb_register_class;
static FZInterfaceClassdbRegisterMethod classdb_register_method;
static FZInterfaceClassdbRegisterProperty classdb_register_property;
static FZInterfaceClassdbRegisterSignal classdb_register_signal;
static FZInterfaceClassdbRegisterConstant classdb_register_constant;
static FZInterfaceClassdbUnregisterClass classdb_unregister_class;
static FZInterfaceEngineRegisterSingleton engine_register_singleton;
static FZInterfaceEngineUnregisterSingleton engine_unregister_singleton;

/* The text of a variant, in a buffer to free(). */
static char *text_of(FZConstVariantPtr v) {
	FZInt length = variant_as_string(v, NULL, 0);
	char *s = (char *)malloc((size_t)length + 1);
	variant_as_string(v, s, length + 1);
	return s;
}

static void set_text(FZVariantPtr r, const char *s) {
	variant_set_string(r, s, -1);
}

/* ------------------------------------------------------------------ instances */

static int live_instances = 0;
static int predelete_count = 0;

typedef struct {
	FZObjectPtr object;
	FZInt value;
} Counter;

typedef struct {
	FZInt bumps;
} Tally;

static FZClassInstancePtr counter_create(void *userdata, FZObjectPtr object) {
	Counter *c = (Counter *)malloc(sizeof(Counter));
	c->object = object;
	c->value = 0;
	live_instances++;
	return c;
}

static void counter_free(void *userdata, FZClassInstancePtr instance) {
	free(instance);
	live_instances--;
}

static void counter_notification(FZClassInstancePtr instance, int what, FZBool reversed) {
	if (what == 1) { /* PREDELETE */
		predelete_count++;
	}
}

static FZBool counter_to_string(FZClassInstancePtr instance, FZVariantPtr r_string) {
	char buf[64];
	sprintf(buf, "<" COUNTER " %d>", (int)((Counter *)instance)->value);
	set_text(r_string, buf);
	return 1;
}

static FZClassInstancePtr tally_create(void *userdata, FZObjectPtr object) {
	Tally *t = (Tally *)malloc(sizeof(Tally));
	t->bumps = 0;
	live_instances++;
	return t;
}

static void tally_free(void *userdata, FZClassInstancePtr instance) {
	free(instance);
	live_instances--;
}

/* ------------------------------------------------------------------ methods */

static void set_counter_value(Counter *c, FZInt value) {
	FZVariantPtr arg = variant_new();
	FZConstVariantPtr args[1];
	c->value = value;
	variant_set_int(arg, value);
	args[0] = arg;
	object_emit_signal(c->object, "changed", args, 1);
	variant_destroy(arg);
}

/* add(amount: int = 1) -> int, capped at MAX_VALUE */
static void m_add(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	Counter *c = (Counter *)self;
	FZInt v = c->value + variant_as_int(args[0]);
	set_counter_value(c, v > MAX_VALUE ? MAX_VALUE : v);
	variant_set_int(r, c->value);
}

static void m_get_value(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	variant_set_int(r, ((Counter *)self)->value);
}

static void m_set_value(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	set_counter_value((Counter *)self, variant_as_int(args[0]));
}

/* greet(name: String) -> "Hello, <name> from <class>" */
static void m_greet(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	char cls[64];
	char *name = text_of(args[0]);
	char *out = (char *)malloc(strlen(name) + 100);
	object_get_class_name(((Counter *)self)->object, cls, sizeof(cls));
	sprintf(out, "Hello, %s from %s", name, cls);
	set_text(r, out);
	free(out);
	free(name);
}

/* static twice(x: int) -> int */
static void m_twice(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	variant_set_int(r, variant_as_int(args[0]) * 2);
}

/* static live_count() -> int, and predelete_count() -> int */
static void m_live_count(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	variant_set_int(r, ud ? predelete_count : live_instances);
}

/* sum(...) -> float: the arguments added up; a non-number is an argument error */
static void m_sum(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	FZFloat total = 0;
	FZInt i;
	for (i = 0; i < argc; i++) {
		int t = variant_get_type(args[i]);
		if (t != FZ_VARIANT_TYPE_INT && t != FZ_VARIANT_TYPE_FLOAT) {
			err->error = FZ_CALL_ERROR_INVALID_ARGUMENT;
			err->argument = (int)i;
			err->expected = FZ_VARIANT_TYPE_FLOAT;
			return;
		}
		total += variant_as_float(args[i]);
	}
	variant_set_float(r, total);
}

/* make_list(n: int) -> [0, 1, ..., n - 1] */
static void m_make_list(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	FZInt i, n = variant_as_int(args[0]);
	FZVariantPtr item = variant_new();
	variant_set_array(r);
	for (i = 0; i < n; i++) {
		variant_set_int(item, i);
		array_append(r, item);
	}
	variant_destroy(item);
}

/* to_dictionary() -> { "value": v, "class": name }; count_keys(d: Dictionary) -> int */
static void m_to_dictionary(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	Counter *c = (Counter *)self;
	char cls[64];
	FZVariantPtr key = variant_new(), value = variant_new();
	variant_set_dictionary(r);
	set_text(key, "value");
	variant_set_int(value, c->value);
	dictionary_set(r, key, value);
	object_get_class_name(c->object, cls, sizeof(cls));
	set_text(key, "class");
	set_text(value, cls);
	dictionary_set(r, key, value);
	variant_destroy(key);
	variant_destroy(value);
}

static void m_count_keys(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	variant_set_int(r, dictionary_size(args[0]));
}

/* call_on(target: Object, method: String, arg) -> what target.method(arg) returned */
static void m_call_on(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	FZObjectPtr target = variant_as_object(args[0]);
	char *method = text_of(args[1]);
	FZCallError call_err;
	if (!target) {
		print_error("call_on: the target is not an object", "m_call_on", __FILE__, __LINE__);
	} else {
		object_call(target, method, &args[2], 1, r, &call_err);
	}
	free(method);
}

/* absorb(other: Counter) -> int: adds another counter's value, read from its instance */
static void m_absorb(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	FZObjectPtr other = variant_as_object(args[0]);
	Counter *o = other ? (Counter *)object_get_extension_instance(other) : NULL;
	if (o) {
		set_counter_value((Counter *)self, ((Counter *)self)->value + o->value);
	}
	variant_set_int(r, ((Counter *)self)->value);
}

static void m_bump(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc, FZVariantPtr r, FZCallError *err) {
	variant_set_int(r, ++((Tally *)self)->bumps);
}

/* ------------------------------------------------------------------ registration */

static FZClassMethodInfo method(const char *name, FZClassMethodCall call, int argc, const char *const *names, const int *types,
		FZBool returns, int return_type) {
	FZClassMethodInfo m;
	memset(&m, 0, sizeof(m));
	m.name = name;
	m.call_func = call;
	m.method_flags = FZ_METHOD_FLAG_NORMAL;
	m.argument_count = argc;
	m.argument_names = names;
	m.argument_types = types;
	m.has_return_value = returns;
	m.return_type = return_type;
	return m;
}

static FZObjectPtr service = NULL;

static void initialize(void *userdata, FZInitializationLevel level) {
	static const char *const amount_names[] = { "amount" };
	static const char *const value_names[] = { "value" };
	static const char *const name_names[] = { "name" };
	static const char *const x_names[] = { "x" };
	static const char *const n_names[] = { "n" };
	static const char *const d_names[] = { "dictionary" };
	static const char *const call_names[] = { "target", "method", "arg" };
	static const char *const other_names[] = { "other" };
	static const int int_type[] = { FZ_VARIANT_TYPE_INT };
	static const int string_type[] = { FZ_VARIANT_TYPE_STRING };
	static const int dict_type[] = { FZ_VARIANT_TYPE_DICTIONARY };
	static const int call_types[] = { FZ_VARIANT_TYPE_OBJECT, FZ_VARIANT_TYPE_STRING, FZ_VARIANT_TYPE_NIL };
	static const int object_type[] = { FZ_VARIANT_TYPE_OBJECT };
	FZClassCreationInfo info;
	FZClassMethodInfo m;
	FZVariantPtr one;
	FZConstVariantPtr defaults[1];

	if (level == FZ_INITIALIZATION_CORE) {
		memset(&info, 0, sizeof(info));
		info.create_instance_func = counter_create;
		info.free_instance_func = counter_free;
		info.notification_func = counter_notification;
		info.to_string_func = counter_to_string;
		classdb_register_class(library, COUNTER, "RefCounted", &info);

		one = variant_new();
		variant_set_int(one, 1);
		defaults[0] = one;
		m = method("add", m_add, 1, amount_names, int_type, 1, FZ_VARIANT_TYPE_INT);
		m.default_argument_count = 1;
		m.default_arguments = defaults;
		classdb_register_method(library, COUNTER, &m);
		variant_destroy(one); /* the engine keeps its own copy */

		m = method("get_value", m_get_value, 0, NULL, NULL, 1, FZ_VARIANT_TYPE_INT);
		m.method_flags |= FZ_METHOD_FLAG_CONST;
		classdb_register_method(library, COUNTER, &m);
		m = method("set_value", m_set_value, 1, value_names, int_type, 0, 0);
		classdb_register_method(library, COUNTER, &m);
		m = method("greet", m_greet, 1, name_names, string_type, 1, FZ_VARIANT_TYPE_STRING);
		classdb_register_method(library, COUNTER, &m);
		m = method("twice", m_twice, 1, x_names, int_type, 1, FZ_VARIANT_TYPE_INT);
		m.method_flags = FZ_METHOD_FLAG_STATIC;
		classdb_register_method(library, COUNTER, &m);
		m = method("live_count", m_live_count, 0, NULL, NULL, 1, FZ_VARIANT_TYPE_INT);
		m.method_flags = FZ_METHOD_FLAG_STATIC;
		classdb_register_method(library, COUNTER, &m);
		m = method("predelete_count", m_live_count, 0, NULL, NULL, 1, FZ_VARIANT_TYPE_INT);
		m.method_flags = FZ_METHOD_FLAG_STATIC;
		m.method_userdata = (void *)1;
		classdb_register_method(library, COUNTER, &m);
		m = method("sum", m_sum, 0, NULL, NULL, 1, FZ_VARIANT_TYPE_FLOAT);
		m.method_flags |= FZ_METHOD_FLAG_VARARG;
		classdb_register_method(library, COUNTER, &m);
		m = method("make_list", m_make_list, 1, n_names, int_type, 1, FZ_VARIANT_TYPE_ARRAY);
		classdb_register_method(library, COUNTER, &m);
		m = method("to_dictionary", m_to_dictionary, 0, NULL, NULL, 1, FZ_VARIANT_TYPE_DICTIONARY);
		classdb_register_method(library, COUNTER, &m);
		m = method("count_keys", m_count_keys, 1, d_names, dict_type, 1, FZ_VARIANT_TYPE_INT);
		classdb_register_method(library, COUNTER, &m);
		m = method("call_on", m_call_on, 3, call_names, call_types, 1, FZ_VARIANT_TYPE_NIL);
		classdb_register_method(library, COUNTER, &m);
		m = method("absorb", m_absorb, 1, other_names, object_type, 1, FZ_VARIANT_TYPE_INT);
		classdb_register_method(library, COUNTER, &m);

		classdb_register_property(library, COUNTER, FZ_VARIANT_TYPE_INT, "value", "set_value", "get_value");
		classdb_register_signal(library, COUNTER, "changed", 1, value_names, int_type);
		classdb_register_constant(library, COUNTER, NULL, "MAX_VALUE", MAX_VALUE);
		classdb_register_constant(library, COUNTER, "Mode", "MODE_UP", 0);
		classdb_register_constant(library, COUNTER, "Mode", "MODE_DOWN", 1);

		memset(&info, 0, sizeof(info));
		info.create_instance_func = tally_create;
		info.free_instance_func = tally_free;
		classdb_register_class(library, TALLY, "Object", &info);
		m = method("bump", m_bump, 0, NULL, NULL, 1, FZ_VARIANT_TYPE_INT);
		classdb_register_method(library, TALLY, &m);
	} else if (level == FZ_INITIALIZATION_SCRIPT) {
		/* A singleton: a Counter starting at 7, kept alive by our own reference. */
		service = classdb_instantiate(COUNTER);
		ref_reference(service);
		((Counter *)object_get_extension_instance(service))->value = 7;
		engine_register_singleton(SERVICE, service);
	}
}

static void deinitialize(void *userdata, FZInitializationLevel level) {
	if (level == FZ_INITIALIZATION_SCRIPT && service) {
		engine_unregister_singleton(SERVICE);
		ref_unreference(service);
		service = NULL;
	} else if (level == FZ_INITIALIZATION_CORE) {
		/* Counter is left for the engine to unregister when the library is unloaded. */
		classdb_unregister_class(library, TALLY);
	}
}

#define GET(m_var, m_type, m_name) m_var = (m_type)get_proc_address(m_name)

FZ_EXTENSION_EXPORT FZBool sample_extension_init(FZInterfaceGetProcAddress get_proc_address, FZLibraryPtr p_library,
		FZInitialization *r_initialization) {
	FZInterfaceGetVersion get_version = (FZInterfaceGetVersion)get_proc_address("get_version");
	FZVersion version;
	get_version(&version);
	if (version.major != FZ_EXTENSION_API_VERSION_MAJOR) {
		return 0;
	}
	library = p_library;
	GET(print_error, FZInterfacePrintError, "print_error");
	GET(variant_new, FZInterfaceVariantNew, "variant_new");
	GET(variant_destroy, FZInterfaceVariantDestroy, "variant_destroy");
	GET(variant_get_type, FZInterfaceVariantGetType, "variant_get_type");
	GET(variant_set_int, FZInterfaceVariantSetInt, "variant_set_int");
	GET(variant_set_float, FZInterfaceVariantSetFloat, "variant_set_float");
	GET(variant_set_string, FZInterfaceVariantSetString, "variant_set_string");
	GET(variant_set_object, FZInterfaceVariantSetObject, "variant_set_object");
	GET(variant_set_array, FZInterfaceVariantSetArray, "variant_set_array");
	GET(variant_set_dictionary, FZInterfaceVariantSetDictionary, "variant_set_dictionary");
	GET(variant_as_int, FZInterfaceVariantAsInt, "variant_as_int");
	GET(variant_as_float, FZInterfaceVariantAsFloat, "variant_as_float");
	GET(variant_as_string, FZInterfaceVariantAsString, "variant_as_string");
	GET(variant_as_object, FZInterfaceVariantAsObject, "variant_as_object");
	GET(array_append, FZInterfaceArrayAppend, "array_append");
	GET(dictionary_size, FZInterfaceDictionarySize, "dictionary_size");
	GET(dictionary_set, FZInterfaceDictionarySet, "dictionary_set");
	GET(object_get_class_name, FZInterfaceObjectGetClassName, "object_get_class_name");
	GET(object_call, FZInterfaceObjectCall, "object_call");
	GET(object_emit_signal, FZInterfaceObjectEmitSignal, "object_emit_signal");
	GET(object_get_extension_instance, FZInterfaceObjectGetExtensionInstance, "object_get_extension_instance");
	GET(ref_reference, FZInterfaceRefReference, "ref_reference");
	GET(ref_unreference, FZInterfaceRefUnreference, "ref_unreference");
	GET(classdb_instantiate, FZInterfaceClassdbInstantiate, "classdb_instantiate");
	GET(classdb_register_class, FZInterfaceClassdbRegisterClass, "classdb_register_class");
	GET(classdb_register_method, FZInterfaceClassdbRegisterMethod, "classdb_register_method");
	GET(classdb_register_property, FZInterfaceClassdbRegisterProperty, "classdb_register_property");
	GET(classdb_register_signal, FZInterfaceClassdbRegisterSignal, "classdb_register_signal");
	GET(classdb_register_constant, FZInterfaceClassdbRegisterConstant, "classdb_register_constant");
	GET(classdb_unregister_class, FZInterfaceClassdbUnregisterClass, "classdb_unregister_class");
	GET(engine_register_singleton, FZInterfaceEngineRegisterSingleton, "engine_register_singleton");
	GET(engine_unregister_singleton, FZInterfaceEngineUnregisterSingleton, "engine_unregister_singleton");
	if (!classdb_register_class || !engine_unregister_singleton || get_proc_address("no_such_function") != NULL) {
		return 0;
	}
	r_initialization->minimum_initialization_level = FZ_INITIALIZATION_CORE;
	r_initialization->userdata = NULL;
	r_initialization->initialize = initialize;
	r_initialization->deinitialize = deinitialize;
	return 1;
}
