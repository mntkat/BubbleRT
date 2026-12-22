// NativeObject and NativeReference: engine objects reached by class and member name, as in
// libsunaba. Sunaba's Haxe API (and fizzle foreign classes) wrap these.
#include "lua_bind.h"

#include "../core/class_db.h"
#include "../core/engine.h"

#include <vector>

// Shared by both types: the object behind argument 1, or NULL when it is gone.
static Object *target(lua_State *L) {
	if (NativeObject *o = lua_tobox<NativeObject>(L, 1)) {
		return o->get();
	}
	if (NativeReference *r = lua_tobox<NativeReference>(L, 1)) {
		return r->get();
	}
	luaL_typerror(L, 1, "NativeObject");
	return NULL;
}

static Object *instantiate(lua_State *L) {
	String name = lua_check_string(L, 1);
	int script_type = luaL_optint(L, 3, 0);
	if (script_type != 0) {
		luaL_error(L, "Script type %d is not supported by BubbleRT (only native classes, type 0).", script_type);
	}
	if (!ClassDB::class_exists(name)) {
		luaL_error(L, "Class '%s' doesn't exist.", name.c_str());
	}
	if (!ClassDB::can_instantiate(name)) {
		luaL_error(L, "Class '%s' can't be instantiated.", name.c_str());
	}
	return ClassDB::instantiate(name);
}

static int no_new(lua_State *L) {
	Object *obj = instantiate(L);
	lua_push_object(L, obj);
	return 1;
}

static int nr_new(lua_State *L) {
	Object *obj = instantiate(L);
	if (obj && !obj->is_ref_counted()) {
		memdelete(obj);
		return luaL_error(L, "Class '%s' is not a RefCounted class: use NativeObject.", lua_tostring(L, 1));
	}
	lua_push_reference(L, obj);
	return 1;
}

static int l_callStatic(lua_State *L) {
	String cls = lua_check_string(L, 1);
	String method = lua_check_string(L, 2);
	Array args = lua_to_array(L, 3);
	std::vector<const Variant *> argptrs;
	const Variant *items = args.ptr();
	for (int i = 0; i < args.size(); i++) {
		argptrs.push_back(&items[i]);
	}
	CallError err;
	const Variant **ap = argptrs.empty() ? NULL : &argptrs[0];
	Variant ret = ClassDB::class_call_static(cls, method, ap, (int)argptrs.size(), err);
	if (err.error != CallError::CALL_OK) {
		ERR_PRINT("callStatic: " + Variant::get_call_error_text(StringName(cls + "." + method), ap,
										 (int)argptrs.size(), err));
	}
	lua_push_variant_box(L, ret);
	return 1;
}

static int l_getService(lua_State *L) {
	lua_push_object(L, Engine::get_singleton_object(lua_check_string(L, 1)));
	if (lua_isnil(L, -1)) {
		// libsunaba gives a null NativeObject rather than nil.
		lua_pop(L, 1);
		lua_pushbox(L, NativeObject());
	}
	return 1;
}

static int l_call(lua_State *L) {
	Object *obj = target(L);
	StringName method = lua_check_string(L, 2);
	Array args = lua_to_array(L, 3);
	if (!obj || !obj->has_method(method)) {
		lua_push_variant_box(L, Variant());
		return 1;
	}
	lua_push_variant_box(L, obj->callv(method, args));
	return 1;
}

static int l_get(lua_State *L) {
	Object *obj = target(L);
	lua_push_variant_box(L, obj ? obj->get(lua_check_string(L, 2)) : Variant());
	return 1;
}

static int l_set(lua_State *L) {
	Object *obj = target(L);
	if (obj) {
		obj->set(lua_check_string(L, 2), lua_to_variant(L, 3));
	}
	return 0;
}

static int l_getClass(lua_State *L) {
	Object *obj = target(L);
	lua_push_string(L, obj ? obj->get_class() : String());
	return 1;
}

static int l_isClass(lua_State *L) {
	Object *obj = target(L);
	lua_pushboolean(L, obj && obj->is_class(lua_check_string(L, 2)));
	return 1;
}

static int l_getMeta(lua_State *L) {
	Object *obj = target(L);
	lua_push_variant_box(L, obj ? obj->get_meta(lua_check_string(L, 2), lua_to_variant(L, 3)) : Variant());
	return 1;
}

static int l_getMetaList(lua_State *L) {
	Object *obj = target(L);
	lua_pushbox(L, obj ? obj->get_meta_list() : Array());
	return 1;
}

static int l_getMethodArgumentCount(lua_State *L) {
	Object *obj = target(L);
	lua_pushinteger(L, obj ? obj->get_method_argument_count(lua_check_string(L, 2)) : -1);
	return 1;
}

static int l_getMethodList(lua_State *L) {
	Object *obj = target(L);
	lua_pushbox(L, obj ? obj->get_method_list() : Array());
	return 1;
}

static int l_getPropertyList(lua_State *L) {
	Object *obj = target(L);
	lua_pushbox(L, obj ? obj->get_property_list() : Array());
	return 1;
}

static int l_getSignalList(lua_State *L) {
	Object *obj = target(L);
	lua_pushbox(L, obj ? obj->get_signal_list() : Array());
	return 1;
}

static int l_hasMeta(lua_State *L) {
	Object *obj = target(L);
	lua_pushboolean(L, obj && obj->has_meta(lua_check_string(L, 2)));
	return 1;
}

static int l_hasMethod(lua_State *L) {
	Object *obj = target(L);
	lua_pushboolean(L, obj && obj->has_method(lua_check_string(L, 2)));
	return 1;
}

static int l_hasSignal(lua_State *L) {
	Object *obj = target(L);
	lua_pushboolean(L, obj && obj->has_signal(lua_check_string(L, 2)));
	return 1;
}

static int l_setMeta(lua_State *L) {
	Object *obj = target(L);
	if (obj) {
		obj->set_meta(lua_check_string(L, 2), lua_to_variant(L, 3));
	}
	return 0;
}

static int l_getSignal(lua_State *L) {
	Object *obj = target(L);
	lua_pushbox(L, Signal(obj, lua_check_string(L, 2)));
	return 1;
}

static int l_connect(lua_State *L) {
	// obj:connect("signal", callable_or_function, flags)
	Object *obj = target(L);
	if (!obj) {
		lua_pushinteger(L, ERR_INVALID_PARAMETER);
		return 1;
	}
	lua_pushinteger(L, obj->connect(lua_check_string(L, 2), lua_to_callable(L, 3), (uint32_t)luaL_optint(L, 4, 0)));
	return 1;
}

static int l_emitSignal(lua_State *L) {
	// obj:emitSignal("signal", args)
	Object *obj = target(L);
	if (!obj) {
		lua_pushinteger(L, ERR_INVALID_PARAMETER);
		return 1;
	}
	lua_pushinteger(L, Signal(obj, lua_check_string(L, 2)).emitv(lua_to_array(L, 3)));
	return 1;
}

static int l_getInstanceId(lua_State *L) {
	Object *obj = target(L);
	lua_pushnumber(L, obj ? (lua_Number)obj->get_instance_id().get() : 0);
	return 1;
}

static int l_isNull(lua_State *L) {
	lua_pushboolean(L, target(L) == NULL);
	return 1;
}

static int nr_isValid(lua_State *L) {
	lua_pushboolean(L, target(L) != NULL);
	return 1;
}

static int no_free(lua_State *L) {
	NativeObject *o = lua_checkbox<NativeObject>(L, 1);
	Object *obj = o->get();
	if (!obj) {
		return 0;
	}
	if (obj->is_ref_counted()) {
		return luaL_error(L, "Can't free a RefCounted object: drop its references instead.");
	}
	o->object = Variant();
	if (!obj->_free_later()) {
		memdelete(obj);
	}
	return 0;
}

static int l_eq(lua_State *L) {
	lua_pushboolean(L, target(L) == lua_to_object(L, 2));
	return 1;
}

static int l_tostring(lua_State *L) {
	Object *obj = target(L);
	lua_push_string(L, obj ? obj->to_string() : String("<null>"));
	return 1;
}

static const luaL_Reg no_statics[] = {
	{ "new", no_new },
	{ "callStatic", l_callStatic },
	{ "getService", l_getService },
	{ NULL, NULL }
};

static const luaL_Reg nr_statics[] = {
	{ "new", nr_new },
	{ "callStatic", l_callStatic },
	{ NULL, NULL }
};

#define COMMON_METHODS                                        \
	{ "call", l_call },                                       \
	{ "get", l_get },                                         \
	{ "set", l_set },                                         \
	{ "getClass", l_getClass },                               \
	{ "isClass", l_isClass },                                 \
	{ "getMeta", l_getMeta },                                 \
	{ "getMetaList", l_getMetaList },                         \
	{ "getMethodArgumentCount", l_getMethodArgumentCount },   \
	{ "getMethodList", l_getMethodList },                     \
	{ "getPropertyList", l_getPropertyList },                 \
	{ "getSignalList", l_getSignalList },                     \
	{ "hasMeta", l_hasMeta },                                 \
	{ "hasMethod", l_hasMethod },                             \
	{ "hasSignal", l_hasSignal },                             \
	{ "setMeta", l_setMeta },                                 \
	{ "getSignal", l_getSignal },                             \
	{ "connect", l_connect },                                 \
	{ "emitSignal", l_emitSignal },                           \
	{ "getInstanceId", l_getInstanceId },                     \
	{ "isNull", l_isNull },                                   \
	{ "eq", l_eq },                                           \
	{ "tostring", l_tostring },                               \
	{ "toString", l_tostring },

static const luaL_Reg no_methods[] = {
	COMMON_METHODS { "free", no_free },
	{ NULL, NULL }
};

static const luaL_Reg nr_methods[] = {
	COMMON_METHODS { "isValid", nr_isValid },
	{ NULL, NULL }
};

static const luaL_Reg meta[] = {
	{ "__eq", l_eq },
	{ "__tostring", l_tostring },
	{ NULL, NULL }
};

void luaopen_NativeObject(lua_State *L) {
	LuaClassDef def = { "NativeObject", no_methods, no_statics, meta, NULL, NULL, lua_box_gc<NativeObject> };
	lua_register_class(L, def);
}

void luaopen_NativeReference(lua_State *L) {
	LuaClassDef def = { "NativeReference", nr_methods, nr_statics, meta, NULL, NULL, lua_box_gc<NativeReference> };
	lua_register_class(L, def);
}
