#include "lua_runtime.h"

#include "../project/embed.h"
#include "lua_bit32.h"

#include <stdio.h>
#include <string.h>

static const char *RUNTIME_KEY = "bubblert.runtime";

LuaRuntime::LuaRuntime() :
		L(NULL),
		reader(NULL),
		reader_userdata(NULL) {
}

LuaRuntime::~LuaRuntime() {
	close();
}

LuaRuntime *LuaRuntime::_get(lua_State *L) {
	lua_getfield(L, LUA_REGISTRYINDEX, RUNTIME_KEY);
	LuaRuntime *rt = static_cast<LuaRuntime *>(lua_touserdata(L, -1));
	lua_pop(L, 1);
	return rt;
}

bool LuaRuntime::init() {
	ERR_FAIL_COND_V_MSG(L != NULL, false, "The Lua runtime is already open.");
	L = luaL_newstate();
	ERR_FAIL_COND_V_MSG(L == NULL, false, "Could not create a Lua state.");
	luaL_openlibs(L);
	lua_open_bit32(L);
	if (embed_is_active()) {
		// The sandbox stops these too; without them, scripts can tell.
		static const char *const removed[][2] = { { "os", "execute" }, { "io", "popen" }, { "package", "loadlib" } };
		for (size_t i = 0; i < sizeof(removed) / sizeof(removed[0]); i++) {
			lua_getglobal(L, removed[i][0]);
			lua_pushnil(L);
			lua_setfield(L, -2, removed[i][1]);
			lua_pop(L, 1);
		}
		lua_getglobal(L, "package");
		lua_pushliteral(L, "");
		lua_setfield(L, -2, "cpath");
		lua_pop(L, 1);
	}

	handle = Ref<LuaStateHandle>(memnew(LuaStateHandle));
	handle->L = L;
	LuaStateHandle::install(L, handle.ptr());
	lua_pushlightuserdata(L, this);
	lua_setfield(L, LUA_REGISTRYINDEX, RUNTIME_KEY);

	luaopen_bubblert(L);

	// package.loaders[2] (the Lua file searcher) is replaced by one that also goes through
	// the file reader; the C searchers stay.
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "loaders");
	lua_pushcfunction(L, _require_loader);
	lua_rawseti(L, -2, 2);
	lua_pop(L, 2);

	lua_pushcfunction(L, _loadfile);
	lua_setglobal(L, "loadfile");
	lua_pushcfunction(L, _dofile);
	lua_setglobal(L, "dofile");

	// bubblert.readfile(path): a file's contents through the reader, or nil.
	lua_newtable(L);
	lua_pushcfunction(L, _readfile);
	lua_setfield(L, -2, "readfile");
	lua_setglobal(L, "bubblert");

	// require("bubblert") is that table, and require("bubblert.<Name>") each binding global,
	// so fizzle foreign classes can bind to them by @require whatever they are named.
	static const char *host_lua =
			"local names = { 'Variant', 'ArrayList', 'Dictionary', 'NativeObject', 'NativeReference',\n"
			"  'Callable', 'Signal', 'Vector2', 'Vector2i', 'Rect2', 'Rect2i', 'Color' }\n"
			"for _, n in ipairs(names) do package.loaded['bubblert.' .. n] = _G[n] end\n"
			"package.loaded.bubblert = bubblert\n"
			"function bubblert.getIoManager() return rawget(_G, '__ioManager') end\n"
			"function bubblert.getAppName() return rawget(_G, '__appName') or '' end\n"
			"function bubblert.getAppType() return rawget(_G, '__appType') or '' end\n"
			"function bubblert.getArgs()\n"
			"  local list, a = ArrayList.new(), rawget(_G, 'arg')\n"
			"  if type(a) == 'table' then for i = 1, #a do list:append(tostring(a[i])) end end\n"
			"  return list\n"
			"end\n"
			// Converters between fizzle values (0-based arrays with a length, dictionaries) and
			// the engine's ArrayList and Dictionary, deep. Need the fizzle runtime loaded.
			"local function fzrt() local ok, m = pcall(require, 'fizzle_runtime') if ok then return m end end\n"
			"function bubblert.toNative(x)\n"
			"  if type(x) ~= 'table' then return x end\n"
			"  local fz, mt = fzrt(), getmetatable(x)\n"
			"  if fz and mt == fz.Array then\n"
			"    local list = ArrayList.new()\n"
			"    for i = 0, x.length - 1 do list:append(bubblert.toNative(x[i])) end\n"
			"    return list\n"
			"  end\n"
			"  if mt == nil and #x > 0 then\n"
			"    local list = ArrayList.new()\n"
			"    for i = 1, #x do list:append(bubblert.toNative(x[i])) end\n"
			"    return list\n"
			"  end\n"
			"  if mt == nil or (fz and mt == fz.Dictionary) then\n"
			"    local d = Dictionary.new()\n"
			"    for k, v in pairs(x) do d:set(k, bubblert.toNative(v)) end\n"
			"    return d\n"
			"  end\n"
			"  return x\n"
			"end\n"
			// The binding class of a userdata ("NativeObject", "Variant", ...), or nil.
			"function bubblert.nativeKind(v)\n"
			"  if type(v) ~= 'userdata' then return nil end\n"
			"  local mt = getmetatable(v)\n"
			"  return mt and mt.__name\n"
			"end\n"
			"function bubblert.toFizzle(v)\n"
			"  local fz = fzrt()\n"
			"  local t = type(v)\n"
			"  if t == 'userdata' then\n"
			"    local mt = getmetatable(v)\n"
			"    local name = mt and mt.__name\n"
			"    if name == 'Variant' then\n"
			"      local ty = v:getType()\n"
			"      if ty == 28 then return bubblert.toFizzle(v:asArrayList()) end\n"
			"      if ty == 27 then return bubblert.toFizzle(v:asDictionary()) end\n"
			"      return bubblert.toFizzle(v:asAny())\n"
			"    elseif name == 'ArrayList' then\n"
			"      local out, n = {}, v:size()\n"
			"      for i = 0, n - 1 do out[i] = bubblert.toFizzle(v:get(i)) end\n"
			"      if fz then return fz.array(out, n) end\n"
			"      out.length = n\n"
			"      return out\n"
			"    elseif name == 'Dictionary' then\n"
			"      local out, keys = {}, v:keys()\n"
			"      for i = 0, keys:size() - 1 do\n"
			"        local k = bubblert.toFizzle(keys:get(i))\n"
			"        out[k] = bubblert.toFizzle(v:get(k))\n"
			"      end\n"
			"      if fz then return fz.dict(out) end\n"
			"      return out\n"
			"    end\n"
			"    return v\n"
			"  end\n"
			"  if t == 'table' and getmetatable(v) == nil then\n"
			// A plain table from asAny()/toTable(): 1-based list or map.
			"    if #v > 0 then\n"
			"      local out, n = {}, #v\n"
			"      for i = 1, n do out[i - 1] = bubblert.toFizzle(v[i]) end\n"
			"      if fz then return fz.array(out, n) end\n"
			"      out.length = n\n"
			"      return out\n"
			"    end\n"
			"    local out = {}\n"
			"    for k, x in pairs(v) do out[k] = bubblert.toFizzle(x) end\n"
			"    if fz then return fz.dict(out) end\n"
			"    return out\n"
			"  end\n"
			"  return v\n"
			"end\n";
	if (luaL_loadbuffer(L, host_lua, strlen(host_lua), "=bubblert") != 0 || lua_pcall(L, 0, 0, 0) != 0) {
		print_error(String("Lua: ") + lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	return true;
}

void LuaRuntime::close() {
	if (!L) {
		return;
	}
	lua_State *state = L;
	// Values still held by the engine see the state as gone from here on.
	handle->L = NULL;
	handle = Ref<LuaStateHandle>();
	L = NULL;
	lua_close(state);
}

void LuaRuntime::set_file_reader(FileReader p_reader, void *p_userdata) {
	reader = p_reader;
	reader_userdata = p_userdata;
}

bool LuaRuntime::read_file(const String &p_path, String &r_data) const {
	if (reader) {
		return reader(reader_userdata, p_path, r_data);
	}
	FILE *f = fopen(p_path.c_str(), "rb");
	if (!f) {
		return false;
	}
	r_data.clear();
	char buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		r_data.append(buf, n);
	}
	fclose(f);
	return true;
}

// Loads p_path as a chunk, pushing the function (0) or an error message (non-zero).
static int load_through(lua_State *L, LuaRuntime *rt, const String &p_path) {
	String data;
	if (!rt || !rt->read_file(p_path, data)) {
		lua_pushfstring(L, "cannot open %s", p_path.c_str());
		return LUA_ERRFILE;
	}
	size_t skip = 0;
	if (data.size() >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
		skip = 3;
	}
	if (data.size() > skip && data[skip] == '#') { // Shebang line, as luaL_loadfile skips it.
		while (skip < data.size() && data[skip] != '\n') {
			skip++;
		}
	}
	String chunkname = "@" + p_path;
	return luaL_loadbuffer(L, data.data() + skip, data.size() - skip, chunkname.c_str());
}

int LuaRuntime::_require_loader(lua_State *L) {
	String name = luaL_checkstring(L, 1);
	LuaRuntime *rt = _get(L);
	String base = name;
	for (size_t i = 0; i < base.size(); i++) {
		if (base[i] == '.') {
			base[i] = '/';
		}
	}
	const char *patterns[2] = { ".lua", "/init.lua" };
	String tried;
	for (int i = 0; i < 2; i++) {
		String path = base + patterns[i];
		String data;
		if (rt && rt->read_file(path, data)) {
			if (load_through(L, rt, path) != 0) {
				luaL_error(L, "error loading module '%s' from file '%s':\n\t%s", name.c_str(), path.c_str(), lua_tostring(L, -1));
			}
			return 1;
		}
		tried += "\n\tno file '" + path + "'";
	}
	lua_pushstring(L, tried.c_str());
	return 1;
}

int LuaRuntime::_readfile(lua_State *L) {
	String path = luaL_checkstring(L, 1);
	LuaRuntime *rt = _get(L);
	String data;
	if (rt && rt->read_file(path, data)) {
		lua_pushlstring(L, data.data(), data.size());
	} else {
		lua_pushnil(L);
	}
	return 1;
}

int LuaRuntime::_loadfile(lua_State *L) {
	String path = luaL_checkstring(L, 1);
	if (load_through(L, _get(L), path) != 0) {
		lua_pushnil(L);
		lua_insert(L, -2);
		return 2;
	}
	return 1;
}

int LuaRuntime::_dofile(lua_State *L) {
	String path = luaL_checkstring(L, 1);
	int base = lua_gettop(L);
	if (load_through(L, _get(L), path) != 0) {
		lua_error(L);
	}
	lua_call(L, 0, LUA_MULTRET);
	return lua_gettop(L) - base;
}

Error LuaRuntime::_run_loaded(int p_status) {
	if (p_status != 0) {
		print_error(String("Lua: ") + lua_tostring(L, -1));
		lua_pop(L, 1);
		return p_status == LUA_ERRFILE ? ERR_FILE_NOT_FOUND : ERR_PARSE_ERROR;
	}
	return lua_pcall_traceback(L, 0, 0) ? OK : ERR_SCRIPT_FAILED;
}

Error LuaRuntime::do_string(const String &p_code, const String &p_chunkname) {
	return do_buffer(p_code.data(), p_code.size(), p_chunkname);
}

Error LuaRuntime::do_buffer(const char *p_data, size_t p_size, const String &p_chunkname) {
	ERR_FAIL_NULL_V(L, ERR_UNCONFIGURED);
	return _run_loaded(luaL_loadbuffer(L, p_data, p_size, p_chunkname.c_str()));
}

Error LuaRuntime::do_file(const String &p_path) {
	ERR_FAIL_NULL_V(L, ERR_UNCONFIGURED);
	return _run_loaded(load_through(L, this, p_path));
}

void LuaRuntime::set_global(const String &p_name, const Variant &p_value) {
	ERR_FAIL_NULL(L);
	lua_push_variant(L, p_value);
	lua_setglobal(L, p_name.c_str());
}

Variant LuaRuntime::get_global(const String &p_name) {
	ERR_FAIL_NULL_V(L, Variant());
	lua_getglobal(L, p_name.c_str());
	Variant v = lua_to_variant(L, -1);
	lua_pop(L, 1);
	return v;
}

Variant LuaRuntime::call_global(const String &p_name, const Array &p_args, Error *r_error) {
	if (r_error) {
		*r_error = OK;
	}
	ERR_FAIL_NULL_V(L, Variant());
	lua_getglobal(L, p_name.c_str());
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		if (r_error) {
			*r_error = ERR_METHOD_NOT_FOUND;
		}
		ERR_FAIL_V_MSG(Variant(), "No global Lua function named '" + p_name + "'.");
	}
	for (int i = 0; i < p_args.size(); i++) {
		lua_push_variant(L, p_args[i]);
	}
	if (!lua_pcall_traceback(L, p_args.size(), 1)) {
		if (r_error) {
			*r_error = ERR_SCRIPT_FAILED;
		}
		return Variant();
	}
	Variant ret = lua_to_variant(L, -1);
	lua_pop(L, 1);
	return ret;
}

void LuaRuntime::bind_object(const String &p_name, Object *p_object) {
	ERR_FAIL_NULL(L);
	if (p_object && p_object->is_ref_counted()) {
		lua_push_reference(L, p_object);
	} else {
		lua_push_object(L, p_object);
	}
	lua_setglobal(L, p_name.c_str());
}
