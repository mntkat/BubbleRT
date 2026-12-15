#include "lua_script_types.h"

#include "../core/class_db.h"
#include "../core/string_utils.h"

#include <vector>

static const char *HANDLE_KEY = "fizzlert.handle";

// LuaStateHandle

LuaStateHandle *LuaStateHandle::get(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, HANDLE_KEY);
	LuaStateHandle *h = static_cast<LuaStateHandle *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	return h;
}

void LuaStateHandle::install(lua_State *L, LuaStateHandle *p_handle) {
	lua_pushlightuserdata(L, p_handle);
	lua_setfield(L, LUA_REGISTRYINDEX, HANDLE_KEY);
}

// LuaRef

LuaRef::LuaRef(lua_State *L, int p_index) :
		ref(LUA_NOREF) {
	handle = Ref<LuaStateHandle>(LuaStateHandle::get(L));
	ERR_FAIL_COND_MSG(handle.is_null(), "This Lua state has no FizzleRT runtime.");
	lua_pushvalue(L, p_index);
	ref = luaL_ref(L, LUA_REGISTRYINDEX);
}

LuaRef::~LuaRef() {
	if (is_valid()) {
		luaL_unref(handle->L, LUA_REGISTRYINDEX, ref);
	}
}

bool LuaRef::belongs_to(lua_State *L) const {
	return is_valid() && LuaStateHandle::get(L) == handle.ptr();
}

bool LuaRef::push(lua_State *L) const {
	if (!belongs_to(L)) {
		lua_pushnil(L);
		return false;
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
	return true;
}

static int traceback_handler(lua_State *L) {
	const char *msg = lua_tostring(L, 1);
	if (!msg) {
		// A thrown table (a fizzle Error, say): use its __tostring if it has one.
		if (luaL_callmeta(L, 1, "__tostring") && lua_isstring(L, -1)) {
			msg = lua_tostring(L, -1);
		} else {
			msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
		}
	}
	lua_getfield(L, LUA_GLOBALSINDEX, "debug");
	if (!lua_istable(L, -1)) {
		lua_pushstring(L, msg);
		return 1;
	}
	lua_getfield(L, -1, "traceback");
	if (!lua_isfunction(L, -1)) {
		lua_pushstring(L, msg);
		return 1;
	}
	lua_pushstring(L, msg);
	lua_pushinteger(L, 2);
	lua_call(L, 2, 1);
	return 1;
}

bool lua_pcall_traceback(lua_State *L, int p_nargs, int p_nresults) {
	int base = lua_gettop(L) - p_nargs;
	lua_pushcfunction(L, traceback_handler);
	lua_insert(L, base);
	int status = lua_pcall(L, p_nargs, p_nresults, base);
	lua_remove(L, base);
	if (status != 0) {
		const char *msg = lua_tostring(L, -1);
		print_error(String("Lua error: ") + (msg ? msg : "(no message)"));
		lua_pop(L, 1);
		return false;
	}
	return true;
}

// ScriptObject

bool ScriptObject::_set(const StringName &p_name, const Variant &p_value) {
	lua_State *L = table ? table->get_state() : NULL;
	if (!L) {
		return false;
	}
	table->push(L);
	lua_push_variant(L, p_value);
	lua_setfield(L, -2, p_name.c_str());
	lua_pop(L, 1);
	return true;
}

bool ScriptObject::_get(const StringName &p_name, Variant &r_ret) const {
	lua_State *L = table ? table->get_state() : NULL;
	if (!L) {
		return false;
	}
	table->push(L);
	lua_getfield(L, -1, p_name.c_str());
	bool found = !lua_isnil(L, -1);
	if (found) {
		r_ret = lua_to_variant(L, -1);
	}
	lua_pop(L, 2);
	return found;
}

String ScriptObject::to_string() {
	lua_State *L = table ? table->get_state() : NULL;
	if (L) {
		table->push(L);
		if (luaL_callmeta(L, -1, "__tostring") && lua_isstring(L, -1)) {
			String s = lua_tostring(L, -1);
			lua_pop(L, 2);
			return s;
		}
		lua_pop(L, 1);
	}
	return "<ScriptObject#" + uitos(get_instance_id().get()) + ">";
}

// ScriptFunction

static Variant call_lua_function(const LuaRef *p_func, const Variant *p_self, const Variant **p_args, int p_argcount,
		CallError &r_error) {
	lua_State *L = p_func ? p_func->get_state() : NULL;
	if (!L) {
		r_error.error = CallError::CALL_ERROR_INSTANCE_IS_NULL;
		return Variant();
	}
	r_error.error = CallError::CALL_OK;
	int top = lua_gettop(L);
	p_func->push(L);
	int nargs = p_argcount;
	if (p_self) {
		lua_push_variant(L, *p_self);
		nargs++;
	}
	for (int i = 0; i < p_argcount; i++) {
		lua_push_variant(L, *p_args[i]);
	}
	Variant ret;
	if (lua_pcall_traceback(L, nargs, 1)) {
		ret = lua_to_variant(L, -1);
	}
	lua_settop(L, top);
	return ret;
}

Variant ScriptFunction::_call_bind(const Variant **p_args, int p_argcount, CallError &r_error) {
	return call_lua_function(func, NULL, p_args, p_argcount, r_error);
}

Variant ScriptFunction::callv(const Array &p_args) {
	std::vector<const Variant *> args;
	const Variant *items = p_args.ptr();
	for (int i = 0; i < p_args.size(); i++) {
		args.push_back(&items[i]);
	}
	CallError err;
	return call_lua_function(func, NULL, args.empty() ? NULL : &args[0], (int)args.size(), err);
}

void ScriptFunction::_bind_methods() {
	ClassDB::bind_vararg_method("call", &ScriptFunction::_call_bind);
	ClassDB::bind_method(D_METHOD("callv", "args"), &ScriptFunction::callv);
}

// LuaCallable

LuaCallable::LuaCallable(lua_State *L, int p_index) :
		func(new LuaRef(L, p_index)) {}

LuaCallable::LuaCallable(lua_State *L, int p_table_index, const StringName &p_method) :
		func(new LuaRef(L, p_table_index)), method(p_method) {}

LuaCallable::~LuaCallable() {
	delete func;
}

uint32_t LuaCallable::hash() const {
	return hash_combine(hash_uint64((uint64_t)(intptr_t)func->get_ref()), method.hash());
}

String LuaCallable::get_as_text() const {
	if (!method.is_empty()) {
		return "<Lua table>::" + method.str();
	}
	return "<Lua function>";
}

bool LuaCallable::equals(const CallableCustom *p_other) const {
	const LuaCallable *other = dynamic_cast<const LuaCallable *>(p_other);
	if (!other || other->method != method) {
		return false;
	}
	lua_State *L = func->get_state();
	if (!L || !other->func->belongs_to(L)) {
		return false;
	}
	func->push(L);
	other->func->push(L);
	bool same = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	return same;
}

bool LuaCallable::push_function(lua_State *L) const {
	if (!func->push(L)) {
		return false;
	}
	if (!method.is_empty()) {
		lua_getfield(L, -1, method.c_str());
		lua_remove(L, -2);
	}
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

void LuaCallable::call(const Variant **p_args, int p_argcount, Variant &r_return, CallError &r_error) const {
	lua_State *L = func->get_state();
	if (!L) {
		r_error.error = CallError::CALL_ERROR_INSTANCE_IS_NULL;
		return;
	}
	r_error.error = CallError::CALL_OK;
	int top = lua_gettop(L);
	if (!push_function(L)) {
		lua_settop(L, top);
		r_error.error = CallError::CALL_ERROR_INVALID_METHOD;
		return;
	}
	int nargs = p_argcount;
	if (!method.is_empty()) {
		func->push(L); // self
		nargs++;
	}
	for (int i = 0; i < p_argcount; i++) {
		lua_push_variant(L, *p_args[i]);
	}
	r_return = Variant();
	if (lua_pcall_traceback(L, nargs, 1)) {
		r_return = lua_to_variant(L, -1);
	}
	lua_settop(L, top);
}

int LuaCallable::get_argument_count(bool &r_is_valid) const {
	// Lua 5.1 cannot tell how many parameters a function has.
	r_is_valid = false;
	return 0;
}

void register_lua_script_types() {
	ClassDB::register_abstract_class<LuaStateHandle>();
	ClassDB::register_abstract_class<ScriptObject>();
	ClassDB::register_abstract_class<ScriptFunction>();
}
