// Callable and Signal, as libsunaba binds them.
#include "lua_bind.h"
#include "lua_script_types.h"

#include <vector>

// Callable

static Callable *cal(lua_State *L) {
	return lua_checkbox<Callable>(L, 1);
}

static int c_new(lua_State *L) {
	// Callable.new(function), Callable.new(table, "method") or Callable.new(nativeObject, "method").
	if (lua_isfunction(L, 1)) {
		lua_pushbox(L, Callable(new LuaCallable(L, 1)));
		return 1;
	}
	if (lua_istable(L, 1)) {
		lua_pushbox(L, Callable(new LuaCallable(L, 1, lua_check_string(L, 2))));
		return 1;
	}
	Object *obj = lua_to_object(L, 1);
	if (obj) {
		lua_pushbox(L, Callable(obj, lua_check_string(L, 2)));
		return 1;
	}
	lua_pushbox(L, Callable());
	return 1;
}

static int c_bind(lua_State *L) {
	lua_pushbox(L, cal(L)->bindv(lua_to_array(L, 2)));
	return 1;
}

static int c_call(lua_State *L) {
	lua_push_variant_box(L, cal(L)->callv(lua_to_array(L, 2)));
	return 1;
}

static int c_callDeferred(lua_State *L) {
	cal(L)->call_deferredv(lua_to_array(L, 2));
	return 0;
}

static int c_getArgumentCount(lua_State *L) {
	lua_pushinteger(L, cal(L)->get_argument_count());
	return 1;
}

static int c_getBoundArguments(lua_State *L) {
	lua_pushbox(L, cal(L)->get_bound_arguments());
	return 1;
}

static int c_getBoundArgumentsCount(lua_State *L) {
	lua_pushinteger(L, cal(L)->get_bound_arguments_count());
	return 1;
}

static int c_getMethod(lua_State *L) {
	lua_push_string(L, cal(L)->get_method().str());
	return 1;
}

static int c_getObject(lua_State *L) {
	lua_push_object(L, cal(L)->get_object());
	return 1;
}

static int c_getReference(lua_State *L) {
	lua_push_reference(L, cal(L)->get_object());
	return 1;
}

static int c_getUnboundArgumentsCount(lua_State *L) {
	lua_pushinteger(L, cal(L)->get_unbound_arguments_count());
	return 1;
}

static int c_hash(lua_State *L) {
	lua_pushnumber(L, cal(L)->hash());
	return 1;
}

static int c_isCustom(lua_State *L) {
	lua_pushboolean(L, cal(L)->is_custom());
	return 1;
}

static int c_isNull(lua_State *L) {
	lua_pushboolean(L, cal(L)->is_null());
	return 1;
}

static int c_isStandard(lua_State *L) {
	lua_pushboolean(L, cal(L)->is_standard());
	return 1;
}

static int c_isValid(lua_State *L) {
	lua_pushboolean(L, cal(L)->is_valid());
	return 1;
}

static int c_unbind(lua_State *L) {
	lua_pushbox(L, cal(L)->unbind(luaL_checkint(L, 2)));
	return 1;
}

static int c_eq(lua_State *L) {
	Callable *other = lua_tobox<Callable>(L, 2);
	lua_pushboolean(L, other && *cal(L) == *other);
	return 1;
}

static int c_tostring(lua_State *L) {
	lua_push_string(L, cal(L)->to_string());
	return 1;
}

// callable(a, b, ...) calls it with those arguments and returns the plain Lua result.
static int c_invoke(lua_State *L) {
	Callable *c = cal(L);
	int n = lua_gettop(L) - 1;
	std::vector<Variant> args(n);
	std::vector<const Variant *> argptrs(n);
	for (int i = 0; i < n; i++) {
		args[i] = lua_to_variant(L, i + 2);
		argptrs[i] = &args[i];
	}
	Variant ret;
	CallError err;
	c->callp(n ? &argptrs[0] : NULL, n, ret, err);
	if (err.error != CallError::CALL_OK) {
		String msg = Variant::get_call_error_text(c->get_object(), c->get_method(), n ? &argptrs[0] : NULL, n, err);
		return luaL_error(L, "%s", msg.c_str());
	}
	lua_push_variant(L, ret);
	return 1;
}

static const luaL_Reg callable_statics[] = {
	{ "new", c_new },
	{ NULL, NULL }
};

static const luaL_Reg callable_methods[] = {
	{ "bind", c_bind },
	{ "call", c_call },
	{ "callDeferred", c_callDeferred },
	{ "getArgumentCount", c_getArgumentCount },
	{ "getBoundArguments", c_getBoundArguments },
	{ "getBoundArgumentsCount", c_getBoundArgumentsCount },
	{ "getMethod", c_getMethod },
	{ "getObject", c_getObject },
	{ "getReference", c_getReference },
	{ "getUnboundArgumentsCount", c_getUnboundArgumentsCount },
	{ "hash", c_hash },
	{ "isCustom", c_isCustom },
	{ "isNull", c_isNull },
	{ "isStandard", c_isStandard },
	{ "isValid", c_isValid },
	{ "unbind", c_unbind },
	{ "eq", c_eq },
	{ "tostring", c_tostring },
	{ "toString", c_tostring },
	{ NULL, NULL }
};

static const luaL_Reg callable_meta[] = {
	{ "__eq", c_eq },
	{ "__tostring", c_tostring },
	{ "__call", c_invoke },
	{ NULL, NULL }
};

void luaopen_Callable(lua_State *L) {
	LuaClassDef def = { "Callable", callable_methods, callable_statics, callable_meta, NULL, NULL,
		lua_box_gc<Callable> };
	lua_register_class(L, def);
}

// Signal

static Signal *sig(lua_State *L) {
	return lua_checkbox<Signal>(L, 1);
}

static int s_new(lua_State *L) {
	// Signal.new() or Signal.new(nativeObjectOrReference, "name").
	if (lua_isnoneornil(L, 1)) {
		lua_pushbox(L, Signal());
		return 1;
	}
	lua_pushbox(L, Signal(lua_to_object(L, 1), lua_check_string(L, 2)));
	return 1;
}

static int s_connect(lua_State *L) {
	Signal *s = sig(L);
	lua_pushinteger(L, s->get_object() ? s->connect(lua_to_callable(L, 2), (uint32_t)luaL_optint(L, 3, 0))
										: ERR_INVALID_PARAMETER);
	return 1;
}

static int s_disconnect(lua_State *L) {
	Signal *s = sig(L);
	if (s->get_object()) {
		s->disconnect(lua_to_callable(L, 2));
	}
	return 0;
}

static int s_emit(lua_State *L) {
	Signal *s = sig(L);
	if (s->get_object()) {
		s->emitv(lua_to_array(L, 2));
	}
	return 0;
}

static int s_getConnections(lua_State *L) {
	lua_pushbox(L, sig(L)->get_connections());
	return 1;
}

static int s_getName(lua_State *L) {
	lua_push_string(L, sig(L)->get_name().str());
	return 1;
}

static int s_getObject(lua_State *L) {
	lua_push_object(L, sig(L)->get_object());
	return 1;
}

static int s_getReference(lua_State *L) {
	lua_push_reference(L, sig(L)->get_object());
	return 1;
}

static int s_hasConnections(lua_State *L) {
	lua_pushboolean(L, sig(L)->has_connections());
	return 1;
}

static int s_isConnected(lua_State *L) {
	lua_pushboolean(L, sig(L)->is_connected(lua_to_callable(L, 2)));
	return 1;
}

static int s_isNull(lua_State *L) {
	lua_pushboolean(L, sig(L)->is_null());
	return 1;
}

static int s_eq(lua_State *L) {
	Signal *other = lua_tobox<Signal>(L, 2);
	lua_pushboolean(L, other && *sig(L) == *other);
	return 1;
}

static int s_tostring(lua_State *L) {
	lua_push_string(L, sig(L)->to_string());
	return 1;
}

static const luaL_Reg signal_statics[] = {
	{ "new", s_new },
	{ NULL, NULL }
};

static const luaL_Reg signal_methods[] = {
	{ "connect", s_connect },
	{ "disconnect", s_disconnect },
	{ "emit", s_emit },
	{ "getConnections", s_getConnections },
	{ "getName", s_getName },
	{ "getObject", s_getObject },
	{ "getReference", s_getReference },
	{ "hasConnections", s_hasConnections },
	{ "isConnected", s_isConnected },
	{ "isNull", s_isNull },
	{ "eq", s_eq },
	{ "tostring", s_tostring },
	{ "toString", s_tostring },
	{ NULL, NULL }
};

static const luaL_Reg signal_meta[] = {
	{ "__eq", s_eq },
	{ "__tostring", s_tostring },
	{ NULL, NULL }
};

void luaopen_Signal(lua_State *L) {
	LuaClassDef def = { "Signal", signal_methods, signal_statics, signal_meta, NULL, NULL, lua_box_gc<Signal> };
	lua_register_class(L, def);
}
