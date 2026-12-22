#include "lua_bind.h"

#include "lua_script_types.h"

#include <math.h>

// Class registration

static int class_index(lua_State *L) {
	// upvalue 1: the methods table; upvalue 2: the fallback function or nil.
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) {
		return 1;
	}
	lua_pop(L, 1);
	if (lua_isfunction(L, lua_upvalueindex(2))) {
		lua_pushvalue(L, lua_upvalueindex(2));
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_call(L, 2, 1);
		return 1;
	}
	lua_pushnil(L);
	return 1;
}

void lua_register_class(lua_State *L, const LuaClassDef &p_def) {
	luaL_newmetatable(L, p_def.name);
	int mt = lua_gettop(L);

	lua_newtable(L);
	if (p_def.methods) {
		luaL_register(L, NULL, p_def.methods);
	}
	if (p_def.index) {
		lua_pushcfunction(L, p_def.index);
	} else {
		lua_pushnil(L);
	}
	lua_pushcclosure(L, class_index, 2);
	lua_setfield(L, mt, "__index");

	if (p_def.newindex) {
		lua_pushcfunction(L, p_def.newindex);
		lua_setfield(L, mt, "__newindex");
	}
	if (p_def.meta) {
		lua_pushvalue(L, mt);
		luaL_register(L, NULL, p_def.meta);
		lua_pop(L, 1);
	}
	if (p_def.gc) {
		lua_pushcfunction(L, p_def.gc);
		lua_setfield(L, mt, "__gc");
	}
	lua_pushstring(L, p_def.name);
	lua_setfield(L, mt, "__name");
	lua_pop(L, 1);

	// The global class table: Name.new(...) and the other static functions.
	lua_getfield(L, LUA_GLOBALSINDEX, p_def.name);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_GLOBALSINDEX, p_def.name);
	}
	if (p_def.statics) {
		luaL_register(L, NULL, p_def.statics);
	}
	lua_pop(L, 1);
}

// Conversions

static bool is_whole(double p_n) {
	return p_n == floor(p_n) && p_n >= -9007199254740992.0 && p_n <= 9007199254740992.0;
}

Variant lua_to_variant(lua_State *L, int p_index) {
	switch (lua_type(L, p_index)) {
		case LUA_TNONE:
		case LUA_TNIL:
			return Variant();
		case LUA_TBOOLEAN:
			return lua_toboolean(L, p_index) != 0;
		case LUA_TNUMBER: {
			double n = lua_tonumber(L, p_index);
			if (is_whole(n)) {
				return (int64_t)n;
			}
			return n;
		}
		case LUA_TSTRING: {
			size_t len;
			const char *s = lua_tolstring(L, p_index, &len);
			return String(s, len);
		}
		case LUA_TTABLE: {
			Ref<ScriptObject> obj = memnew(ScriptObject);
			obj->table = new LuaRef(L, p_index);
			return Variant(obj);
		}
		case LUA_TFUNCTION:
			return Callable(new LuaCallable(L, p_index));
		case LUA_TUSERDATA: {
			if (Variant *v = lua_tobox<Variant>(L, p_index)) {
				return *v;
			}
			if (NativeObject *o = lua_tobox<NativeObject>(L, p_index)) {
				return o->object;
			}
			if (NativeReference *r = lua_tobox<NativeReference>(L, p_index)) {
				return Variant(r->ref);
			}
			if (Array *a = lua_tobox<Array>(L, p_index)) {
				return *a;
			}
			if (Dictionary *d = lua_tobox<Dictionary>(L, p_index)) {
				return *d;
			}
			if (Callable *c = lua_tobox<Callable>(L, p_index)) {
				return *c;
			}
			if (Signal *s = lua_tobox<Signal>(L, p_index)) {
				return *s;
			}
			if (Vector2 *v2 = lua_tobox<Vector2>(L, p_index)) {
				return *v2;
			}
			if (Vector2i *v2i = lua_tobox<Vector2i>(L, p_index)) {
				return *v2i;
			}
			if (Rect2 *r2 = lua_tobox<Rect2>(L, p_index)) {
				return *r2;
			}
			if (Rect2i *r2i = lua_tobox<Rect2i>(L, p_index)) {
				return *r2i;
			}
			if (Color *c2 = lua_tobox<Color>(L, p_index)) {
				return *c2;
			}
			return Variant();
		}
		default:
			return Variant();
	}
}

void lua_push_object(lua_State *L, Object *p_object) {
	if (!p_object) {
		lua_pushnil(L);
		return;
	}
	lua_pushbox(L, NativeObject(p_object));
}

void lua_push_reference(lua_State *L, Object *p_object) {
	RefCounted *rc = Object::cast_to<RefCounted>(p_object);
	if (!rc) {
		lua_pushnil(L);
		return;
	}
	lua_pushbox(L, NativeReference(Ref<RefCounted>(rc)));
}

static void push_variant(lua_State *L, const Variant &p_value, int p_depth) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			lua_pushnil(L);
			return;
		case Variant::BOOL:
			lua_pushboolean(L, p_value.as_bool());
			return;
		case Variant::INT:
			lua_pushnumber(L, (lua_Number)p_value.as_int());
			return;
		case Variant::FLOAT:
			lua_pushnumber(L, p_value.as_float());
			return;
		case Variant::STRING:
		case Variant::STRING_NAME:
			lua_push_string(L, p_value.as_string());
			return;
		case Variant::VECTOR2:
			lua_pushbox(L, p_value.as_vector2());
			return;
		case Variant::VECTOR2I:
			lua_pushbox(L, p_value.as_vector2i());
			return;
		case Variant::RECT2:
			lua_pushbox(L, p_value.as_rect2());
			return;
		case Variant::RECT2I:
			lua_pushbox(L, p_value.as_rect2i());
			return;
		case Variant::COLOR:
			lua_pushbox(L, p_value.as_color());
			return;
		case Variant::CALLABLE:
			lua_pushbox(L, p_value.as_callable());
			return;
		case Variant::SIGNAL:
			lua_pushbox(L, p_value.as_signal());
			return;
		case Variant::ARRAY: {
			luaL_checkstack(L, 4, "nesting too deep");
			if (p_depth > 100) {
				lua_pushnil(L);
				return;
			}
			Array a = p_value.as_array();
			lua_createtable(L, a.size(), 0);
			for (int i = 0; i < a.size(); i++) {
				push_variant(L, a[i], p_depth + 1);
				lua_rawseti(L, -2, i + 1); // 1-based, as Lua tables are.
			}
			return;
		}
		case Variant::DICTIONARY: {
			luaL_checkstack(L, 4, "nesting too deep");
			if (p_depth > 100) {
				lua_pushnil(L);
				return;
			}
			Dictionary d = p_value.as_dictionary();
			Array keys = d.keys();
			lua_createtable(L, 0, d.size());
			for (int i = 0; i < keys.size(); i++) {
				push_variant(L, keys[i], p_depth + 1);
				push_variant(L, d.get(keys[i]), p_depth + 1);
				if (lua_isnil(L, -2)) {
					lua_pop(L, 2);
				} else {
					lua_rawset(L, -3);
				}
			}
			return;
		}
		case Variant::OBJECT: {
			Object *obj = p_value.as_object();
			if (!obj) {
				lua_pushnil(L);
				return;
			}
			// A ScriptObject or ScriptFunction from this state gives back its Lua value.
			if (ScriptObject *so = Object::cast_to<ScriptObject>(obj)) {
				if (so->table && so->table->push(L)) {
					return;
				}
				lua_pop(L, 1);
			}
			if (ScriptFunction *sf = Object::cast_to<ScriptFunction>(obj)) {
				if (sf->func && sf->func->push(L)) {
					return;
				}
				lua_pop(L, 1);
			}
			if (obj->is_ref_counted()) {
				lua_push_reference(L, obj);
			} else {
				lua_push_object(L, obj);
			}
			return;
		}
		default:
			lua_push_variant_box(L, p_value);
			return;
	}
}

void lua_push_variant(lua_State *L, const Variant &p_value) {
	push_variant(L, p_value, 0);
}

void lua_push_variant_box(lua_State *L, const Variant &p_value) {
	lua_pushbox(L, p_value);
}

Array lua_to_array(lua_State *L, int p_index) {
	if (lua_isnoneornil(L, p_index)) {
		return Array();
	}
	if (Array *a = lua_tobox<Array>(L, p_index)) {
		return *a;
	}
	if (Variant *v = lua_tobox<Variant>(L, p_index)) {
		if (v->get_type() == Variant::ARRAY) {
			return v->as_array();
		}
	}
	if (lua_istable(L, p_index)) {
		Array a;
		int n = (int)lua_objlen(L, p_index);
		for (int i = 1; i <= n; i++) {
			lua_rawgeti(L, p_index, i);
			a.push_back(lua_to_variant(L, -1));
			lua_pop(L, 1);
		}
		return a;
	}
	luaL_typerror(L, p_index, "ArrayList");
	return Array();
}

Callable lua_to_callable(lua_State *L, int p_index) {
	if (Callable *c = lua_tobox<Callable>(L, p_index)) {
		return *c;
	}
	if (lua_isfunction(L, p_index)) {
		return Callable(new LuaCallable(L, p_index));
	}
	if (Variant *v = lua_tobox<Variant>(L, p_index)) {
		if (v->get_type() == Variant::CALLABLE) {
			return v->as_callable();
		}
	}
	luaL_typerror(L, p_index, "Callable");
	return Callable();
}

Object *lua_to_object(lua_State *L, int p_index) {
	if (NativeObject *o = lua_tobox<NativeObject>(L, p_index)) {
		return o->get();
	}
	if (NativeReference *r = lua_tobox<NativeReference>(L, p_index)) {
		return r->get();
	}
	if (Variant *v = lua_tobox<Variant>(L, p_index)) {
		return v->as_object();
	}
	return NULL;
}

void luaopen_bubblert(lua_State *L) {
	luaopen_Vector2(L);
	luaopen_Vector2i(L);
	luaopen_Rect2(L);
	luaopen_Rect2i(L);
	luaopen_Color(L);
	luaopen_ArrayList(L);
	luaopen_Dictionary(L);
	luaopen_Callable(L);
	luaopen_Signal(L);
	luaopen_Variant(L);
	luaopen_NativeObject(L);
	luaopen_NativeReference(L);
}
