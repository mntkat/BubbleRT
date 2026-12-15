// ArrayList (Array) and Dictionary, as libsunaba binds them. Indices are 0-based, as in Godot.
#include "lua_bind.h"

#include "../core/json.h"

// ArrayList

static Array *arr(lua_State *L) {
	return lua_checkbox<Array>(L, 1);
}

#define ARR_VOID(m_name, m_expr) \
	static int a_##m_name(lua_State *L) { \
		Array *a = arr(L);               \
		m_expr;                          \
		return 0;                        \
	}
#define ARR_VARIANT(m_name, m_expr)           \
	static int a_##m_name(lua_State *L) {     \
		Array *a = arr(L);                    \
		lua_push_variant_box(L, m_expr);      \
		return 1;                             \
	}
#define ARR_INT(m_name, m_expr)               \
	static int a_##m_name(lua_State *L) {     \
		Array *a = arr(L);                    \
		lua_pushnumber(L, (lua_Number)(m_expr)); \
		return 1;                             \
	}
#define ARR_BOOL(m_name, m_expr)              \
	static int a_##m_name(lua_State *L) {     \
		Array *a = arr(L);                    \
		lua_pushboolean(L, (m_expr) ? 1 : 0); \
		return 1;                             \
	}
#define ARR_ARRAY(m_name, m_expr)             \
	static int a_##m_name(lua_State *L) {     \
		Array *a = arr(L);                    \
		lua_pushbox(L, Array(m_expr));        \
		return 1;                             \
	}

static int a_new(lua_State *L) {
	// ArrayList.new() or ArrayList.new({1, 2, 3}).
	lua_pushbox(L, lua_isnoneornil(L, 1) ? Array() : lua_to_array(L, 1).duplicate());
	return 1;
}

ARR_VOID(append, a->append(lua_to_variant(L, 2)))
ARR_VOID(appendArray, a->append_array(lua_to_array(L, 2)))
ARR_VOID(assign, a->assign(lua_to_array(L, 2)))
ARR_VARIANT(back, a->back())
ARR_INT(bsearch, a->bsearch(lua_to_variant(L, 2), lua_isnoneornil(L, 3) ? true : lua_toboolean(L, 3) != 0))
ARR_VOID(clear, a->clear())
ARR_INT(count, lua_isnoneornil(L, 2) ? a->size() : a->count(lua_to_variant(L, 2)))
ARR_ARRAY(duplicate, a->duplicate(lua_toboolean(L, 2) != 0))
ARR_VOID(erase, a->erase(lua_to_variant(L, 2)))
ARR_VOID(fill, a->fill(lua_to_variant(L, 2)))
ARR_ARRAY(filter, a->filter(lua_to_callable(L, 2)))
ARR_ARRAY(map, a->map(lua_to_callable(L, 2)))
ARR_INT(find, a->find(lua_to_variant(L, 2), luaL_optint(L, 3, 0)))
ARR_VARIANT(front, a->front())
ARR_VARIANT(get, a->get(luaL_checkint(L, 2)))
ARR_BOOL(has, a->has(lua_to_variant(L, 2)))
ARR_INT(hash, a->hash())
ARR_VOID(insert, a->insert(luaL_checkint(L, 2), lua_to_variant(L, 3)))
ARR_BOOL(isEmpty, a->is_empty())
ARR_BOOL(isReadOnly, a->is_read_only())
ARR_VOID(makeReadOnly, a->make_read_only())
ARR_VARIANT(max, a->max())
ARR_VARIANT(min, a->min())
ARR_VARIANT(pickRandom, a->pick_random())
ARR_VARIANT(popAt, a->pop_at(luaL_checkint(L, 2)))
ARR_VARIANT(popBack, a->pop_back())
ARR_VARIANT(popFront, a->pop_front())
ARR_VOID(pushBack, a->push_back(lua_to_variant(L, 2)))
ARR_VOID(pushFront, a->push_front(lua_to_variant(L, 2)))
ARR_VOID(removeAt, a->remove_at(luaL_checkint(L, 2)))
ARR_VOID(resize, a->resize(luaL_checkint(L, 2)))
ARR_VOID(reverse, a->reverse())
ARR_INT(rfind, a->rfind(lua_to_variant(L, 2), luaL_optint(L, 3, -1)))
ARR_VOID(set, a->set(luaL_checkint(L, 2), lua_to_variant(L, 3)))
ARR_VOID(shuffle, a->shuffle())
ARR_INT(size, a->size())
ARR_ARRAY(slice, a->slice(luaL_checkint(L, 2), luaL_optint(L, 3, FZ_INT32_MAX), luaL_optint(L, 4, 1),
		lua_toboolean(L, 5) != 0))
ARR_VOID(sortCustom, a->sort_custom(lua_to_callable(L, 2)))
ARR_BOOL(eq, *a == lua_to_array(L, 2))

static int a_sort(lua_State *L) {
	Array *a = arr(L);
	if (lua_isnoneornil(L, 2)) {
		a->sort();
	} else {
		a->sort_custom(lua_to_callable(L, 2));
	}
	return 0;
}

// A Lua table copy of the items (1-based).
static int a_toTable(lua_State *L) {
	lua_push_variant(L, *arr(L));
	return 1;
}

static int a_tostring(lua_State *L) {
	lua_pushfstring(L, "<Array size=%d>", arr(L)->size());
	return 1;
}

static int a_index(lua_State *L) {
	// arr[i], 0-based; only reached for keys that are not methods.
	Array *a = arr(L);
	if (lua_type(L, 2) != LUA_TNUMBER) {
		lua_pushnil(L);
		return 1;
	}
	int i = (int)lua_tointeger(L, 2);
	if (i < 0 || i >= a->size()) {
		lua_pushnil(L);
		return 1;
	}
	lua_push_variant_box(L, (*a)[i]);
	return 1;
}

static int a_newindex(lua_State *L) {
	Array *a = arr(L);
	if (lua_type(L, 2) == LUA_TNUMBER) {
		a->set((int)lua_tointeger(L, 2), lua_to_variant(L, 3));
		return 0;
	}
	return luaL_error(L, "ArrayList: cannot assign to field '%s'", lua_tostring(L, 2));
}

static int a_len(lua_State *L) {
	lua_pushinteger(L, arr(L)->size());
	return 1;
}

static const luaL_Reg array_statics[] = {
	{ "new", a_new },
	{ NULL, NULL }
};

static const luaL_Reg array_methods[] = {
	{ "append", a_append },
	{ "appendArray", a_appendArray },
	{ "assign", a_assign },
	{ "back", a_back },
	{ "bsearch", a_bsearch },
	{ "clear", a_clear },
	{ "count", a_count },
	{ "duplicate", a_duplicate },
	{ "erase", a_erase },
	{ "fill", a_fill },
	{ "filter", a_filter },
	{ "map", a_map },
	{ "find", a_find },
	{ "front", a_front },
	{ "get", a_get },
	{ "has", a_has },
	{ "hash", a_hash },
	{ "insert", a_insert },
	{ "isEmpty", a_isEmpty },
	{ "isReadOnly", a_isReadOnly },
	{ "makeReadOnly", a_makeReadOnly },
	{ "max", a_max },
	{ "min", a_min },
	{ "pickRandom", a_pickRandom },
	{ "popAt", a_popAt },
	{ "popBack", a_popBack },
	{ "popFront", a_popFront },
	{ "pushBack", a_pushBack },
	{ "pushFront", a_pushFront },
	{ "removeAt", a_removeAt },
	{ "resize", a_resize },
	{ "reverse", a_reverse },
	{ "rfind", a_rfind },
	{ "set", a_set },
	{ "shuffle", a_shuffle },
	{ "size", a_size },
	{ "slice", a_slice },
	{ "sort", a_sort },
	{ "sortCustom", a_sortCustom },
	{ "toTable", a_toTable },
	{ "tostring", a_tostring },
	{ "toString", a_tostring },
	{ "eq", a_eq },
	{ NULL, NULL }
};

static const luaL_Reg array_meta[] = {
	{ "__len", a_len },
	{ "__tostring", a_tostring },
	{ "__eq", a_eq },
	{ NULL, NULL }
};

void luaopen_ArrayList(lua_State *L) {
	LuaClassDef def = { "ArrayList", array_methods, array_statics, array_meta, a_index, a_newindex,
		lua_box_gc<Array> };
	lua_register_class(L, def);
}

// Dictionary

static Dictionary *dict(lua_State *L) {
	return lua_checkbox<Dictionary>(L, 1);
}

static Dictionary to_dictionary(lua_State *L, int p_index) {
	if (Dictionary *d = lua_tobox<Dictionary>(L, p_index)) {
		return *d;
	}
	if (Variant *v = lua_tobox<Variant>(L, p_index)) {
		if (v->get_type() == Variant::DICTIONARY) {
			return v->as_dictionary();
		}
	}
	if (lua_istable(L, p_index)) {
		Dictionary d;
		lua_pushnil(L);
		while (lua_next(L, p_index < 0 ? p_index - 1 : p_index)) {
			d.set(lua_to_variant(L, -2), lua_to_variant(L, -1));
			lua_pop(L, 1);
		}
		return d;
	}
	luaL_typerror(L, p_index, "Dictionary");
	return Dictionary();
}

static int d_new(lua_State *L) {
	// Dictionary.new() or Dictionary.new({a = 1}).
	lua_pushbox(L, lua_isnoneornil(L, 1) ? Dictionary() : to_dictionary(L, 1).duplicate());
	return 1;
}

static int d_assign(lua_State *L) {
	dict(L)->assign(to_dictionary(L, 2));
	return 0;
}

static int d_clear(lua_State *L) {
	dict(L)->clear();
	return 0;
}

static int d_duplicate(lua_State *L) {
	lua_pushbox(L, dict(L)->duplicate(lua_toboolean(L, 2) != 0));
	return 1;
}

static int d_erase(lua_State *L) {
	lua_pushboolean(L, dict(L)->erase(lua_to_variant(L, 2)));
	return 1;
}

static int d_findKey(lua_State *L) {
	lua_push_variant_box(L, dict(L)->find_key(lua_to_variant(L, 2)));
	return 1;
}

static int d_get(lua_State *L) {
	lua_push_variant_box(L, dict(L)->get(lua_to_variant(L, 2), lua_to_variant(L, 3)));
	return 1;
}

static int d_getOrAdd(lua_State *L) {
	lua_push_variant_box(L, dict(L)->get_or_add(lua_to_variant(L, 2), lua_to_variant(L, 3)));
	return 1;
}

static int d_has(lua_State *L) {
	lua_pushboolean(L, dict(L)->has(lua_to_variant(L, 2)));
	return 1;
}

static int d_hasAll(lua_State *L) {
	lua_pushboolean(L, dict(L)->has_all(lua_to_array(L, 2)));
	return 1;
}

static int d_hash(lua_State *L) {
	lua_pushnumber(L, dict(L)->hash());
	return 1;
}

static int d_isEmpty(lua_State *L) {
	lua_pushboolean(L, dict(L)->is_empty());
	return 1;
}

static int d_isReadOnly(lua_State *L) {
	lua_pushboolean(L, dict(L)->is_read_only());
	return 1;
}

static int d_keys(lua_State *L) {
	lua_pushbox(L, dict(L)->keys());
	return 1;
}

static int d_makeReadOnly(lua_State *L) {
	dict(L)->make_read_only();
	return 0;
}

static int d_merge(lua_State *L) {
	dict(L)->merge(to_dictionary(L, 2), lua_toboolean(L, 3) != 0);
	return 0;
}

static int d_merged(lua_State *L) {
	lua_pushbox(L, dict(L)->merged(to_dictionary(L, 2), lua_toboolean(L, 3) != 0));
	return 1;
}

static int d_recursiveEqual(lua_State *L) {
	lua_pushboolean(L, dict(L)->recursive_equal(to_dictionary(L, 2), luaL_optint(L, 3, 0)));
	return 1;
}

static int d_set(lua_State *L) {
	dict(L)->set(lua_to_variant(L, 2), lua_to_variant(L, 3));
	return 0;
}

static int d_size(lua_State *L) {
	lua_pushinteger(L, dict(L)->size());
	return 1;
}

static int d_sort(lua_State *L) {
	dict(L)->sort();
	return 0;
}

static int d_values(lua_State *L) {
	lua_pushbox(L, dict(L)->values());
	return 1;
}

static int d_toTable(lua_State *L) {
	lua_push_variant(L, *dict(L));
	return 1;
}

static int d_tostring(lua_State *L) {
	lua_push_string(L, JSON::stringify(*dict(L), "  "));
	return 1;
}

static int d_eq(lua_State *L) {
	lua_pushboolean(L, *dict(L) == to_dictionary(L, 2));
	return 1;
}

static int d_index(lua_State *L) {
	// dict[key]; only reached for keys that are not methods.
	Dictionary *d = dict(L);
	const Variant *v = d->getptr(lua_to_variant(L, 2));
	if (!v) {
		lua_pushnil(L);
		return 1;
	}
	lua_push_variant_box(L, *v);
	return 1;
}

static int d_newindex(lua_State *L) {
	dict(L)->set(lua_to_variant(L, 2), lua_to_variant(L, 3));
	return 0;
}

static int d_len(lua_State *L) {
	lua_pushinteger(L, dict(L)->size());
	return 1;
}

static const luaL_Reg dict_statics[] = {
	{ "new", d_new },
	{ NULL, NULL }
};

static const luaL_Reg dict_methods[] = {
	{ "assign", d_assign },
	{ "clear", d_clear },
	{ "duplicate", d_duplicate },
	{ "erase", d_erase },
	{ "findKey", d_findKey },
	{ "get", d_get },
	{ "getOrAdd", d_getOrAdd },
	{ "has", d_has },
	{ "hasAll", d_hasAll },
	{ "hash", d_hash },
	{ "isEmpty", d_isEmpty },
	{ "isReadOnly", d_isReadOnly },
	{ "keys", d_keys },
	{ "makeReadOnly", d_makeReadOnly },
	{ "merge", d_merge },
	{ "merged", d_merged },
	{ "recursiveEqual", d_recursiveEqual },
	{ "recursiveEquals", d_recursiveEqual },
	{ "set", d_set },
	{ "size", d_size },
	{ "sort", d_sort },
	{ "values", d_values },
	{ "toTable", d_toTable },
	{ "tostring", d_tostring },
	{ "toString", d_tostring },
	{ "eq", d_eq },
	{ NULL, NULL }
};

static const luaL_Reg dict_meta[] = {
	{ "__len", d_len },
	{ "__tostring", d_tostring },
	{ "__eq", d_eq },
	{ NULL, NULL }
};

void luaopen_Dictionary(lua_State *L) {
	LuaClassDef def = { "Dictionary", dict_methods, dict_statics, dict_meta, d_index, d_newindex,
		lua_box_gc<Dictionary> };
	lua_register_class(L, def);
}
