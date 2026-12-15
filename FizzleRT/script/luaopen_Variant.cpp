// The Variant userdata: Variant.new(x), the from* constructors and the as* conversions
// (libsunaba's luaopen_Variant_*.cpp).
#include "lua_bind.h"
#include "lua_script_types.h"

#include "../core/json.h"

static Variant *self(lua_State *L) {
	return lua_checkbox<Variant>(L, 1);
}

// Construction

static int l_new(lua_State *L) {
	lua_push_variant_box(L, lua_to_variant(L, 1));
	return 1;
}

static int l_fromFloat64(lua_State *L) {
	lua_push_variant_box(L, (double)luaL_checknumber(L, 1));
	return 1;
}

static int l_fromInt64(lua_State *L) {
	lua_push_variant_box(L, (int64_t)luaL_checknumber(L, 1));
	return 1;
}

static int l_fromString(lua_State *L) {
	lua_push_variant_box(L, lua_check_string(L, 1));
	return 1;
}

static int l_fromArrayList(lua_State *L) {
	lua_push_variant_box(L, lua_to_array(L, 1));
	return 1;
}

static int l_fromObject(lua_State *L) {
	lua_push_variant_box(L, lua_to_object(L, 1));
	return 1;
}

static int l_fromTable(lua_State *L) {
	if (!lua_istable(L, 1)) {
		lua_push_variant_box(L, Variant());
		return 1;
	}
	lua_push_variant_box(L, lua_to_variant(L, 1));
	return 1;
}

static int l_fromFunction(lua_State *L) {
	if (!lua_isfunction(L, 1)) {
		lua_push_variant_box(L, Variant());
		return 1;
	}
	Ref<ScriptFunction> f = memnew(ScriptFunction);
	f->func = new LuaRef(L, 1);
	lua_push_variant_box(L, Variant(f));
	return 1;
}

// Type

static int l_getType(lua_State *L) {
	lua_pushinteger(L, self(L)->get_type());
	return 1;
}

static int l_getTypeName(lua_State *L) {
	lua_push_string(L, Variant::get_type_name((Variant::Type)luaL_checkint(L, 1)));
	return 1;
}

// Conversions

static int l_asString(lua_State *L) {
	lua_push_string(L, self(L)->as_string());
	return 1;
}

static int l_asInt(lua_State *L) {
	lua_pushnumber(L, (lua_Number)self(L)->as_int());
	return 1;
}

static int l_asInt32(lua_State *L) {
	lua_pushinteger(L, self(L)->as_int32());
	return 1;
}

static int l_asFloat(lua_State *L) {
	lua_pushnumber(L, self(L)->as_float());
	return 1;
}

static int l_asBool(lua_State *L) {
	lua_pushboolean(L, self(L)->as_bool());
	return 1;
}

static int l_asVector2(lua_State *L) {
	lua_pushbox(L, self(L)->as_vector2());
	return 1;
}

static int l_asVector2i(lua_State *L) {
	lua_pushbox(L, self(L)->as_vector2i());
	return 1;
}

static int l_asRect2(lua_State *L) {
	lua_pushbox(L, self(L)->as_rect2());
	return 1;
}

static int l_asRect2i(lua_State *L) {
	lua_pushbox(L, self(L)->as_rect2i());
	return 1;
}

static int l_asColor(lua_State *L) {
	lua_pushbox(L, self(L)->as_color());
	return 1;
}

static int l_asArrayList(lua_State *L) {
	lua_pushbox(L, self(L)->as_array());
	return 1;
}

static int l_asDictionary(lua_State *L) {
	lua_pushbox(L, self(L)->as_dictionary());
	return 1;
}

static int l_asCallable(lua_State *L) {
	lua_pushbox(L, self(L)->as_callable());
	return 1;
}

static int l_asSignal(lua_State *L) {
	lua_pushbox(L, self(L)->as_signal());
	return 1;
}

static int l_asObject(lua_State *L) {
	lua_push_object(L, self(L)->as_object());
	return 1;
}

static int l_asReference(lua_State *L) {
	lua_push_reference(L, self(L)->as_object());
	return 1;
}

static int l_asTable(lua_State *L) {
	ScriptObject *so = Object::cast_to<ScriptObject>(self(L)->as_object());
	if (!so || !so->table || !so->table->push(L)) {
		lua_pushnil(L);
	}
	return 1;
}

static int l_asFunction(lua_State *L) {
	Variant *v = self(L);
	ScriptFunction *sf = Object::cast_to<ScriptFunction>(v->as_object());
	if (sf && sf->func && sf->func->push(L)) {
		return 1;
	}
	if (v->get_type() == Variant::CALLABLE) {
		LuaCallable *lc = dynamic_cast<LuaCallable *>(v->as_callable().get_custom());
		if (lc && lc->push_function(L)) {
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

// The plain Lua value: a table for a ScriptObject, a number for a number, and so on.
static int l_asAny(lua_State *L) {
	lua_push_variant(L, *self(L));
	return 1;
}

static int l_isNull(lua_State *L) {
	Variant *v = self(L);
	lua_pushboolean(L, v->is_nil() || (v->get_type() == Variant::OBJECT && !v->as_object()));
	return 1;
}

static int l_tostring(lua_State *L) {
	lua_push_string(L, self(L)->stringify());
	return 1;
}

static int l_toJson(lua_State *L) {
	lua_push_string(L, JSON::stringify(*self(L), luaL_optstring(L, 2, "")));
	return 1;
}

static int l_eq(lua_State *L) {
	lua_pushboolean(L, *self(L) == lua_to_variant(L, 2));
	return 1;
}

static int l_hash(lua_State *L) {
	lua_pushnumber(L, self(L)->hash());
	return 1;
}

static int l_duplicate(lua_State *L) {
	lua_push_variant_box(L, self(L)->duplicate(lua_toboolean(L, 2) != 0));
	return 1;
}

static const luaL_Reg statics[] = {
	{ "new", l_new },
	{ "fromFloat64", l_fromFloat64 },
	{ "fromFloat32", l_fromFloat64 },
	{ "fromInt64", l_fromInt64 },
	{ "fromString", l_fromString },
	{ "fromArrayList", l_fromArrayList },
	{ "fromObject", l_fromObject },
	{ "fromReference", l_fromObject },
	{ "fromTable", l_fromTable },
	{ "fromFunction", l_fromFunction },
	{ "getTypeName", l_getTypeName },
	{ NULL, NULL }
};

static const luaL_Reg methods[] = {
	{ "getType", l_getType },
	{ "asString", l_asString },
	{ "asInt", l_asInt },
	{ "asInt32", l_asInt32 },
	{ "asFloat", l_asFloat },
	{ "asBool", l_asBool },
	{ "asVector2", l_asVector2 },
	{ "asVector2i", l_asVector2i },
	{ "asRect2", l_asRect2 },
	{ "asRect2i", l_asRect2i },
	{ "asColor", l_asColor },
	{ "asArrayList", l_asArrayList },
	{ "asDictionary", l_asDictionary },
	{ "asCallable", l_asCallable },
	{ "asSignal", l_asSignal },
	{ "asObject", l_asObject },
	{ "asReference", l_asReference },
	{ "asTable", l_asTable },
	{ "asFunction", l_asFunction },
	{ "asAny", l_asAny },
	{ "isNull", l_isNull },
	{ "tostring", l_tostring },
	{ "toString", l_tostring },
	{ "toJson", l_toJson },
	{ "eq", l_eq },
	{ "hash", l_hash },
	{ "duplicate", l_duplicate },
	{ NULL, NULL }
};

static const luaL_Reg meta[] = {
	{ "__tostring", l_tostring },
	{ "__eq", l_eq },
	{ NULL, NULL }
};

void luaopen_Variant(lua_State *L) {
	LuaClassDef def = { "Variant", methods, statics, meta, NULL, NULL, lua_box_gc<Variant> };
	lua_register_class(L, def);
}
