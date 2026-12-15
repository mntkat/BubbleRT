// lua_script_types.h - engine values that hold Lua values: ScriptObject (a table),
// ScriptFunction (a function) and LuaCallable (a function as a Callable), as in libsunaba.
#ifndef FZ_LUA_SCRIPT_TYPES_H
#define FZ_LUA_SCRIPT_TYPES_H

#include "lua_bind.h"

// Shared by everything that holds a Lua value. The runtime clears `L` when it closes the
// state, so Lua values outliving it are dropped instead of touching freed memory.
class LuaStateHandle : public RefCounted {
	FZCLASS(LuaStateHandle, RefCounted)

protected:
	static void _bind_methods() {}

public:
	lua_State *L;
	LuaStateHandle() :
			L(NULL) {}

	// The handle of the state L (or a coroutine of it) belongs to.
	static LuaStateHandle *get(lua_State *L);
	static void install(lua_State *L, LuaStateHandle *p_handle);
};

// A reference to a Lua value, kept in the registry.
class LuaRef {
	Ref<LuaStateHandle> handle;
	int ref;
	FZ_DISALLOW_COPY(LuaRef)

public:
	LuaRef() :
			ref(LUA_NOREF) {}
	LuaRef(lua_State *L, int p_index);
	~LuaRef();

	bool is_valid() const { return ref != LUA_NOREF && handle.is_valid() && handle->L != NULL; }
	// Whether L is (a coroutine of) the state the value lives in.
	bool belongs_to(lua_State *L) const;
	// Pushes the value onto L; pushes nil and returns false if the state is gone.
	bool push(lua_State *L) const;
	lua_State *get_state() const { return is_valid() ? handle->L : NULL; }
	int get_ref() const { return ref; }
};

// Calls the function under p_nargs arguments on L with a traceback handler. On error prints
// the message and traceback and returns false, leaving nothing on the stack.
bool lua_pcall_traceback(lua_State *L, int p_nargs, int p_nresults);

// A Lua table as an engine object. Its fields read and write as properties.
class ScriptObject : public RefCounted {
	FZCLASS(ScriptObject, RefCounted)

protected:
	static void _bind_methods() {}
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;

public:
	LuaRef *table;
	ScriptObject() :
			table(NULL) {}
	~ScriptObject() { delete table; }
	virtual String to_string();
};

// A Lua function as an engine object, callable with call(...).
class ScriptFunction : public RefCounted {
	FZCLASS(ScriptFunction, RefCounted)

protected:
	static void _bind_methods();
	Variant _call_bind(const Variant **p_args, int p_argcount, CallError &r_error);

public:
	LuaRef *func;
	ScriptFunction() :
			func(NULL) {}
	~ScriptFunction() { delete func; }
	Variant callv(const Array &p_args);
};

// A Lua function as a Callable; with a method name, calls self[method](self, ...).
class LuaCallable : public CallableCustom {
	LuaRef *func; // The function, or the table when `method` is set.
	StringName method;

public:
	LuaCallable(lua_State *L, int p_index);
	LuaCallable(lua_State *L, int p_table_index, const StringName &p_method);
	~LuaCallable();

	virtual uint32_t hash() const;
	virtual String get_as_text() const;
	virtual bool equals(const CallableCustom *p_other) const;
	virtual StringName get_method() const { return method; }
	virtual bool is_valid() const { return func->is_valid(); }
	virtual void call(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const;
	virtual int get_argument_count(bool &r_is_valid) const;

	// Pushes the function (and returns true), or nil.
	bool push_function(lua_State *L) const;
};

void register_lua_script_types();

#endif
