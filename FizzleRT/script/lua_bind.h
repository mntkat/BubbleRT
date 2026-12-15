// lua_bind.h - helpers for binding the core to Lua 5.1, in the style of libsunaba's
// LuaBridge bindings: engine values are userdata with camelCase methods (Variant, ArrayList,
// Dictionary, NativeObject, NativeReference, Callable, Signal, Vector2, ...).
//
// Lua is compiled as C++ (see build.bat), so lua_error() throws a C++ exception and the
// destructors of C++ locals run when a binding raises a Lua error.
#ifndef FZ_LUA_BIND_H
#define FZ_LUA_BIND_H

#include "../core/callable.h"
#include "../core/dictionary.h"
#include "../core/object.h"
#include "../core/ref_counted.h"
#include "../core/variant.h"

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#include <new>

// Userdata types

template <class T>
struct LuaTypeName;

#define FZ_LUA_TYPE(m_type, m_name)                          \
	template <>                                              \
	struct LuaTypeName<m_type> {                             \
		static const char *get() { return m_name; }          \
	};

// An engine object as Lua sees it (libsunaba's NativeObject). Holding the object in a Variant
// keeps a reference counted object alive and makes a freed one read as null.
struct NativeObject {
	Variant object;

	NativeObject() {}
	explicit NativeObject(Object *p_object) :
			object(p_object) {}
	Object *get() const { return object.as_object(); }
};

// A reference counted engine object (libsunaba's NativeReference).
struct NativeReference {
	Ref<RefCounted> ref;

	NativeReference() {}
	explicit NativeReference(const Ref<RefCounted> &p_ref) :
			ref(p_ref) {}
	RefCounted *get() const { return ref.ptr(); }
};

FZ_LUA_TYPE(Variant, "Variant")
FZ_LUA_TYPE(Array, "ArrayList")
FZ_LUA_TYPE(Dictionary, "Dictionary")
FZ_LUA_TYPE(NativeObject, "NativeObject")
FZ_LUA_TYPE(NativeReference, "NativeReference")
FZ_LUA_TYPE(Callable, "Callable")
FZ_LUA_TYPE(Signal, "Signal")
FZ_LUA_TYPE(Vector2, "Vector2")
FZ_LUA_TYPE(Vector2i, "Vector2i")
FZ_LUA_TYPE(Rect2, "Rect2")
FZ_LUA_TYPE(Rect2i, "Rect2i")
FZ_LUA_TYPE(Color, "Color")

// Pushes a copy of p_value as a userdata of its Lua type.
template <class T>
T *lua_pushbox(lua_State *L, const T &p_value) {
	void *mem = lua_newuserdata(L, sizeof(T));
	T *box = new (mem) T(p_value);
	luaL_getmetatable(L, LuaTypeName<T>::get());
	lua_setmetatable(L, -2);
	return box;
}

// The value at p_index if it is a userdata of T's Lua type, else NULL.
template <class T>
T *lua_tobox(lua_State *L, int p_index) {
	void *p = lua_touserdata(L, p_index);
	if (!p || !lua_getmetatable(L, p_index)) {
		return NULL;
	}
	luaL_getmetatable(L, LuaTypeName<T>::get());
	bool same = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	return same ? static_cast<T *>(p) : NULL;
}

// Like lua_tobox, raising a Lua error if the value has another type.
template <class T>
T *lua_checkbox(lua_State *L, int p_index) {
	T *box = lua_tobox<T>(L, p_index);
	if (!box) {
		luaL_typerror(L, p_index, LuaTypeName<T>::get());
	}
	return box;
}

template <class T>
int lua_box_gc(lua_State *L) {
	T *box = lua_tobox<T>(L, 1);
	if (box) {
		box->~T();
	}
	return 0;
}

// Class registration

struct LuaClassDef {
	const char *name;
	const luaL_Reg *methods; // obj:method(...)
	const luaL_Reg *statics; // Name.function(...), including Name.new
	const luaL_Reg *meta; // __tostring, __eq, __add, __len, ...
	lua_CFunction index; // Called for keys that are not methods (fields, arr[i]); may be NULL.
	lua_CFunction newindex; // Called for every assignment; may be NULL.
	lua_CFunction gc;
};

// Creates the metatable and the global class table.
void lua_register_class(lua_State *L, const LuaClassDef &p_def);

// Conversions (libsunaba's ScriptObject::luaToGd and gdToLua)

// Any Lua value to a Variant: numbers that are whole become INT, tables ScriptObjects,
// functions Callables, and engine userdata their values.
Variant lua_to_variant(lua_State *L, int p_index);
// A Variant to the plain Lua value when there is one: nil, booleans, numbers, strings,
// tables (copied from Arrays and Dictionaries), NativeObject or NativeReference for objects.
// Other types are pushed as a Variant userdata.
void lua_push_variant(lua_State *L, const Variant &p_value);
// A Variant as a Variant userdata, as bound methods returning Variant give it.
void lua_push_variant_box(lua_State *L, const Variant &p_value);
// An argument given as an ArrayList, a Lua sequence (1-based) or nil.
Array lua_to_array(lua_State *L, int p_index);
// An argument given as a Callable or a Lua function.
Callable lua_to_callable(lua_State *L, int p_index);
// An object given as a NativeObject, NativeReference or Variant.
Object *lua_to_object(lua_State *L, int p_index);
void lua_push_object(lua_State *L, Object *p_object); // NativeObject, or nil.
void lua_push_reference(lua_State *L, Object *p_object); // NativeReference, or nil.

FZ_INLINE String lua_check_string(lua_State *L, int p_index) {
	size_t len;
	const char *s = luaL_checklstring(L, p_index, &len);
	return String(s, len);
}

FZ_INLINE void lua_push_string(lua_State *L, const String &p_str) {
	lua_pushlstring(L, p_str.data(), p_str.size());
}

// Registers every binding in L (the libsunaba globals).
void luaopen_fizzlert(lua_State *L);
void luaopen_Variant(lua_State *L);
void luaopen_ArrayList(lua_State *L);
void luaopen_Dictionary(lua_State *L);
void luaopen_NativeObject(lua_State *L);
void luaopen_NativeReference(lua_State *L);
void luaopen_Callable(lua_State *L);
void luaopen_Signal(lua_State *L);
void luaopen_Vector2(lua_State *L);
void luaopen_Vector2i(lua_State *L);
void luaopen_Rect2(lua_State *L);
void luaopen_Rect2i(lua_State *L);
void luaopen_Color(lua_State *L);

#endif
