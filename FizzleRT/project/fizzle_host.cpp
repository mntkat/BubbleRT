#include "fizzle_host.h"

#include "../core/string_utils.h"
#include "fs.h"

String fizzle_find_compiler() {
	String env = fs_get_env("FIZZLERT_FIZZLE");
	if (!env.empty() && fs_file_exists(env)) {
		return env;
	}
	String dir = fs_get_exe_dir();
	const char *candidates[2] = { "fizzle.lua", "lib/fizzle.lua" };
	for (int i = 0; i < 2; i++) {
		String p = path_join(dir, candidates[i]);
		if (fs_file_exists(p)) {
			return p;
		}
	}
	return String();
}

// Runs a Lua chunk with string arguments; leaves p_nresults results on the stack on success.
static bool run_chunk(lua_State *L, const String &p_code, const char *p_name, const std::vector<String> &p_args, int p_nresults) {
	if (luaL_loadbuffer(L, p_code.data(), p_code.size(), p_name) != 0) {
		print_error(String("Lua: ") + lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	for (size_t i = 0; i < p_args.size(); i++) {
		lua_pushlstring(L, p_args[i].data(), p_args[i].size());
	}
	return lua_pcall_traceback(L, (int)p_args.size(), p_nresults);
}

bool fizzle_load(LuaRuntime &p_runtime, const String &p_compiler_path) {
	lua_State *L = p_runtime.get_state();
	ERR_FAIL_NULL_V(L, false);
	String code;
	if (p_compiler_path.empty() || !fs_read_file(p_compiler_path, code)) {
		print_error("Cannot find the fizzle compiler (fizzle.lua). Put it next to FizzleRT.exe or set FIZZLERT_FIZZLE.");
		return false;
	}
	std::vector<String> args;
	args.push_back("fizzle");
	if (!run_chunk(L, code, "@fizzle.lua", args, 1)) {
		return false;
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		print_error("fizzle.lua did not return a module table.");
		return false;
	}
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "loaded");
	lua_pushvalue(L, -3);
	lua_setfield(L, -2, "fizzle");
	lua_pop(L, 2);
	lua_setglobal(L, "fizzle");
	return true;
}

static const char *CHECK_GLUE =
		"local entry, root, dir = ...\n"
		"if root ~= '' then fizzle.seturlroot(root, dir) end\n"
		"local ok, msg = fizzle.check(entry)\n"
		"if root ~= '' then fizzle.seturlroot(root) end\n"
		"return ok, msg or ''\n";

bool fizzle_check(LuaRuntime &p_runtime, const String &p_entry, const String &p_root_url, const String &p_root_dir, String &r_diagnostics) {
	lua_State *L = p_runtime.get_state();
	ERR_FAIL_NULL_V(L, false);
	std::vector<String> args;
	args.push_back(p_entry);
	args.push_back(p_root_url);
	args.push_back(p_root_dir);
	if (!run_chunk(L, CHECK_GLUE, "=fizzle_check", args, 2)) {
		r_diagnostics = "The fizzle type checker failed to run.";
		return false;
	}
	bool ok = lua_toboolean(L, -2) != 0;
	size_t len = 0;
	const char *msg = lua_tolstring(L, -1, &len);
	r_diagnostics = msg ? String(msg, len) : String();
	lua_pop(L, 2);
	return ok;
}

static const char *SETUP_GLUE =
		"local root = ...\n"
		"fizzle.setreader(fizzlert.readfile)\n"
		"if root ~= '' then fizzle.seturlroot(root, '.') end\n"
		"for i = 2, select('#', ...) do\n"
		"  local lib = select(i, ...)\n"
		"  if lib ~= '' then fizzle.seturlroot(lib, '@lib' .. (i - 2)) end\n"
		"end\n"
		// require('Name') also finds Name.fz in the package (fizzle.install() only looks on disk).
		"table.insert(package.loaders, 2, function(name)\n"
		"  local path = string.gsub(name, '%.', '/') .. '.fz'\n"
		"  if fizzlert.readfile(path) == nil then return \"\\n\\tno file '\" .. path .. \"'\" end\n"
		"  local f, err = fizzle.loadfile(path)\n"
		"  if not f then error(err, 0) end\n"
		"  return f\n"
		"end)\n";

bool fizzle_setup_for_package(LuaRuntime &p_runtime, const String &p_root_url, const std::vector<String> &p_library_roots) {
	lua_State *L = p_runtime.get_state();
	ERR_FAIL_NULL_V(L, false);
	std::vector<String> args;
	args.push_back(p_root_url);
	for (size_t i = 0; i < p_library_roots.size(); i++) {
		args.push_back(p_library_roots[i]);
	}
	return run_chunk(L, SETUP_GLUE, "=fizzle_setup", args, 0);
}

static const char *RUN_GLUE =
		"local entry = ...\n"
		"local f, err = fizzle.loadfile(entry)\n"
		"if not f then error(err, 0) end\n"
		"return f()\n";

Error fizzle_run(LuaRuntime &p_runtime, const String &p_entry) {
	lua_State *L = p_runtime.get_state();
	ERR_FAIL_NULL_V(L, ERR_UNCONFIGURED);
	std::vector<String> args;
	args.push_back(p_entry);
	return run_chunk(L, RUN_GLUE, "=fizzle_run", args, 0) ? OK : ERR_SCRIPT_FAILED;
}
