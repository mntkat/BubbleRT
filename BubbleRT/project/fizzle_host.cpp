#include "fizzle_host.h"

#include "../core/string_utils.h"
#include "fs.h"
#include "zip.h"

#include <stdio.h>
#include <stdlib.h>

String fizzle_find_compiler() {
	String env = fs_get_env("BUBBLERT_FIZZLE");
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
		print_error("Cannot find the fizzle compiler (fizzle.lua). Put it next to BubbleRT or set BUBBLERT_FIZZLE.");
		return false;
	}
#ifdef __3DS__
	// The compiler makes much garbage. This collects it sooner: a third less memory for a little more time.
	lua_gc(L, LUA_GCSETPAUSE, 100);
	lua_gc(L, LUA_GCSETSTEPMUL, 400);
#endif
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
		// Files are read through the runtime's reader, so other URL roots (libraries) resolve.
		"fizzle.setreader(bubblert.readfile)\n"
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

static const char *PACKAGE_LOADER_GLUE =
		// require('Name') also finds Name.fz in the app (fizzle.install() only looks on disk).
		"table.insert(package.loaders, 2, function(name)\n"
		"  local path = string.gsub(name, '%.', '/') .. '.fz'\n"
		"  if bubblert.readfile(path) == nil then return \"\\n\\tno file '\" .. path .. \"'\" end\n"
		"  local f, err = fizzle.loadfile(path)\n"
		"  if not f then error(err, 0) end\n"
		"  return f\n"
		"end)\n";

bool fizzle_setup_for_package(LuaRuntime &p_runtime) {
	lua_State *L = p_runtime.get_state();
	ERR_FAIL_NULL_V(L, false);
	std::vector<String> none;
	return run_chunk(L, "fizzle.setreader(bubblert.readfile)", "=fizzle_setup", none, 0) && run_chunk(L, PACKAGE_LOADER_GLUE, "=fizzle_setup", none, 0);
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

// Compiled programs

namespace {

struct CompiledProgram {
	struct Module {
		String name, source, lua;
	};
	String compiler; // The checksum of the compiler that made it.
	std::vector<String> files; // Each file the compiler asked for, then its checksum.
	String runtime;
	std::vector<Module> modules; // The entry first.
};

} // namespace

static String checksum(const String &p_data) {
	char text[16];
	sprintf(text, "%08x", (unsigned)crc32(p_data.data(), p_data.size()));
	return text;
}

// Of a file that a program reads, or "-" if there is none.
static String file_checksum(const LuaRuntime &p_runtime, const String &p_path) {
	String data;
	return p_runtime.read_file(p_path, data) ? checksum(data) : String("-");
}

// The file is a list of strings, each after its length and a line break: this, the compiler's
// checksum, how many strings the files are, those, the runtime, and each module's three.
// build_3ds.py writes it too.
static const char *COMPILED_MAGIC = "fizzle compiled 1";

static String number(size_t p_number) {
	char text[16];
	sprintf(text, "%u", (unsigned)p_number);
	return text;
}

static void put(String &r_data, const String &p_text) {
	r_data += number(p_text.size()) + "\n";
	r_data += p_text;
}

static bool take(const String &p_data, size_t &r_at, String &r_text) {
	size_t size = 0;
	size_t at = r_at;
	while (at < p_data.size() && p_data[at] >= '0' && p_data[at] <= '9' && size < p_data.size()) {
		size = size * 10 + (p_data[at++] - '0');
	}
	if (at == r_at || at >= p_data.size() || p_data[at] != '\n' || size > p_data.size() - at - 1) {
		return false;
	}
	r_text = p_data.substr(at + 1, size);
	r_at = at + 1 + size;
	return true;
}

static bool read_compiled(const String &p_path, CompiledProgram &r_program) {
	String data, text;
	size_t at = 0;
	r_program = CompiledProgram();
	if (!fs_file_exists(p_path) || !fs_read_file(p_path, data) || !take(data, at, text) || text != COMPILED_MAGIC || !take(data, at, r_program.compiler) || !take(data, at, text)) {
		return false;
	}
	for (int left = atoi(text.c_str()); left > 0; left--) {
		if (!take(data, at, text)) {
			return false;
		}
		r_program.files.push_back(text);
	}
	if (r_program.files.size() % 2 != 0 || !take(data, at, r_program.runtime)) {
		return false;
	}
	while (at < data.size()) {
		CompiledProgram::Module m;
		if (!take(data, at, m.name) || !take(data, at, m.source) || !take(data, at, m.lua)) {
			return false;
		}
		r_program.modules.push_back(m);
	}
	return !r_program.modules.empty();
}

static bool is_current(const LuaRuntime &p_runtime, const CompiledProgram &p_program, const String &p_compiler) {
	if (p_program.compiler != p_compiler) {
		return false;
	}
	for (size_t i = 0; i < p_program.files.size(); i += 2) {
		if (file_checksum(p_runtime, p_program.files[i]) != p_program.files[i + 1]) {
			return false;
		}
	}
	return true;
}

static bool write_compiled(const String &p_path, const CompiledProgram &p_program) {
	String data;
	put(data, COMPILED_MAGIC);
	put(data, p_program.compiler);
	put(data, number(p_program.files.size()));
	for (size_t i = 0; i < p_program.files.size(); i++) {
		put(data, p_program.files[i]);
	}
	put(data, p_program.runtime);
	for (size_t i = 0; i < p_program.modules.size(); i++) {
		put(data, p_program.modules[i].name);
		put(data, p_program.modules[i].source);
		put(data, p_program.modules[i].lua);
	}
	return fs_write_file(p_path, data);
}

static const char *COMPILE_GLUE =
		"local entry = ...\n"
		"local files, seen = {}, {}\n"
		"fizzle.setreader(function(path)\n"
		"  if not seen[path] then seen[path] = true files[#files + 1] = path end\n"
		"  return bubblert.readfile(path)\n"
		"end)\n"
		"local modules, err = fizzle.compilefile(entry)\n"
		"if not modules then error(err, 0) end\n"
		"return modules, files, fizzle.runtimesource\n";

static bool read_through(void *p_userdata, const String &p_path, String &r_data) {
	return static_cast<const LuaRuntime *>(p_userdata)->read_file(p_path, r_data);
}

static String string_field(lua_State *L, const char *p_name) {
	lua_getfield(L, -1, p_name);
	size_t len = 0;
	const char *s = lua_tolstring(L, -1, &len);
	String text = s ? String(s, len) : String();
	lua_pop(L, 1);
	return text;
}

// The compiler needs much memory, so it has a Lua state of its own, which goes when it is done.
static bool compile_program(LuaRuntime &p_runtime, const String &p_compiler_path, const String &p_entry, CompiledProgram &r_program) {
	LuaRuntime rt;
	if (!rt.init()) {
		return false;
	}
	rt.set_file_reader(read_through, &p_runtime);
	std::vector<String> args;
	args.push_back(p_entry);
	if (!fizzle_load(rt, p_compiler_path) || !run_chunk(rt.get_state(), COMPILE_GLUE, "=fizzle_compile", args, 3)) {
		return false;
	}
	lua_State *L = rt.get_state();
	size_t len = 0;
	const char *runtime = lua_tolstring(L, -1, &len);
	r_program.runtime = runtime ? String(runtime, len) : String();
	for (int i = 1; i <= (int)lua_objlen(L, -2); i++) {
		lua_rawgeti(L, -2, i);
		String path = lua_tostring(L, -1);
		lua_pop(L, 1);
		r_program.files.push_back(path);
		r_program.files.push_back(file_checksum(p_runtime, path));
	}
	for (int i = 1; i <= (int)lua_objlen(L, -3); i++) {
		lua_rawgeti(L, -3, i);
		CompiledProgram::Module m;
		m.name = string_field(L, "name");
		m.source = string_field(L, "source");
		m.lua = string_field(L, "lua");
		lua_pop(L, 1);
		r_program.modules.push_back(m);
	}
	lua_pop(L, 3);
	return !r_program.modules.empty();
}

// require("fizzle") in a compiled program.
static int load_compiler(lua_State *L) {
	LuaRuntime *rt = static_cast<LuaRuntime *>(lua_touserdata(L, lua_upvalueindex(1)));
	bool ok = fizzle_load(*rt, fizzle_find_compiler());
	if (!ok) {
		return luaL_error(L, "cannot load the fizzle compiler");
	}
	lua_getglobal(L, "fizzle");
	return 1;
}

static const char *COMPILED_GLUE =
		"local load_compiler = ...\n"
		"package.preload.fizzle = function()\n"
		"  local fizzle = load_compiler()\n"
		"  fizzle.setreader(bubblert.readfile)\n"
		"  return fizzle\n"
		"end\n"
		"fizzle = setmetatable({}, {\n"
		"  __index = function(_, k) return require('fizzle')[k] end,\n"
		"  __newindex = function(_, k, v) require('fizzle')[k] = v end })\n";

static bool preload(lua_State *L, const CompiledProgram::Module &p_module) {
	if (luaL_loadbuffer(L, p_module.lua.data(), p_module.lua.size(), p_module.source.c_str()) != 0) {
		print_error(String("Lua: ") + lua_tostring(L, -1));
		lua_pop(L, 1);
		return false;
	}
	lua_getglobal(L, "package");
	lua_getfield(L, -1, "preload");
	lua_pushvalue(L, -3);
	lua_setfield(L, -2, p_module.name.c_str());
	lua_pop(L, 3);
	return true;
}

static bool run_compiled(LuaRuntime &p_runtime, const CompiledProgram &p_program) {
	lua_State *L = p_runtime.get_state();
	CompiledProgram::Module runtime;
	runtime.name = "fizzle_runtime";
	runtime.source = "=fizzle_runtime";
	runtime.lua = p_program.runtime;
	if (!preload(L, runtime)) {
		return false;
	}
	if (luaL_loadstring(L, COMPILED_GLUE) != 0) {
		return false;
	}
	lua_pushlightuserdata(L, &p_runtime);
	lua_pushcclosure(L, load_compiler, 1);
	if (!lua_pcall_traceback(L, 1, 0) || !run_chunk(L, PACKAGE_LOADER_GLUE, "=fizzle_setup", std::vector<String>(), 0)) {
		return false;
	}
	for (size_t i = 1; i < p_program.modules.size(); i++) {
		CompiledProgram::Module m = p_program.modules[i];
		m.source = "@" + m.source;
		if (!preload(L, m)) {
			return false;
		}
	}
	const CompiledProgram::Module &entry = p_program.modules[0];
	return run_chunk(L, entry.lua, ("@" + entry.source).c_str(), std::vector<String>(), 0);
}

Error fizzle_run_compiled(LuaRuntime &p_runtime, const String &p_compiler_path, const String &p_entry, const String &p_dir) {
	ERR_FAIL_COND_V(!p_runtime.is_open(), ERR_UNCONFIGURED);
	String compiler, source;
	if (p_compiler_path.empty() || !fs_read_file(p_compiler_path, compiler)) {
		print_error("Cannot find the fizzle compiler (fizzle.lua). Put it next to BubbleRT or set BUBBLERT_FIZZLE.");
		return ERR_CANT_OPEN;
	}
	compiler = checksum(compiler);
	if (!p_runtime.read_file(p_entry, source)) {
		print_error("Cannot read " + p_entry);
		return ERR_FILE_NOT_FOUND;
	}
	String name = checksum(p_entry + "\n" + source) + ".fzc";
	String path = path_join(p_dir, name);
	CompiledProgram program;
	bool found = (read_compiled(path_join(fs_get_exe_dir(), "compiled/" + name), program) && is_current(p_runtime, program, compiler)) || (read_compiled(path, program) && is_current(p_runtime, program, compiler));
	if (!found) {
		program = CompiledProgram();
		program.compiler = compiler;
		if (!compile_program(p_runtime, p_compiler_path, p_entry, program)) {
			return ERR_SCRIPT_FAILED;
		}
		if (!fs_make_dir(p_dir) || !write_compiled(path, program)) {
			WARN_PRINT("Cannot write " + path + "; the app is compiled again the next time.");
		}
	}
	return run_compiled(p_runtime, program) ? OK : ERR_SCRIPT_FAILED;
}
