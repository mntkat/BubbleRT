#include "app.h"

#include "../core/json.h"
#include "../core/message_queue.h"
#include "../core/string_utils.h"
#include "../script/lua_runtime.h"
#include "fizzle_host.h"
#include "package.h"

static void set_arg_table(lua_State *L, const String &p_script, const std::vector<String> &p_args) {
	lua_newtable(L);
	lua_pushstring(L, p_script.c_str());
	lua_rawseti(L, -2, 0);
	for (size_t i = 0; i < p_args.size(); i++) {
		lua_pushstring(L, p_args[i].c_str());
		lua_rawseti(L, -2, (int)i + 1);
	}
	lua_setglobal(L, "arg");
}

int app_run_package(const String &p_path, const std::vector<String> &p_libraries, const std::vector<String> &p_args) {
	PackageSet packages;
	if (packages.open_app(p_path) != OK) {
		return 1;
	}
	for (size_t i = 0; i < p_libraries.size(); i++) {
		if (packages.add_library(p_libraries[i]) != OK) {
			return 1;
		}
	}
	const PackageHeader &header = packages.get_app()->get_header();
	if (!header.is_app()) {
		print_error(p_path + " is a " + header.type + ", not an app.");
		return 1;
	}

	LuaRuntime rt;
	if (!rt.init()) {
		return 1;
	}
	rt.set_file_reader(PackageSet::reader, &packages);
	set_arg_table(rt.get_state(), header.luabin, p_args);

	Error err;
	if (header.runtime == "fizzle") {
		if (!fizzle_load(rt, fizzle_find_compiler())) {
			return 1;
		}
		std::vector<String> lib_roots;
		for (int i = 0; i < packages.get_library_count(); i++) {
			lib_roots.push_back(packages.get_library(i)->get_header().root_url);
		}
		if (!fizzle_setup_for_package(rt, header.root_url, lib_roots)) {
			return 1;
		}
		err = fizzle_run(rt, header.luabin);
	} else if (header.runtime == "sunaba-lua" || header.runtime == "lua") {
		err = rt.do_file(header.luabin);
	} else {
		print_error(p_path + ": unsupported runtime '" + header.runtime + "'.");
		return 1;
	}
	MessageQueue::flush();
	rt.close();
	return err == OK ? 0 : 1;
}

int app_run_file(const String &p_path, const std::vector<String> &p_args) {
	LuaRuntime rt;
	if (!rt.init()) {
		return 1;
	}
	set_arg_table(rt.get_state(), p_path, p_args);
	Error err;
	if (str_ends_with(p_path, ".fz")) {
		if (!fizzle_load(rt, fizzle_find_compiler())) {
			return 1;
		}
		err = fizzle_run(rt, p_path);
	} else {
		err = rt.do_file(p_path);
	}
	MessageQueue::flush();
	rt.close();
	return err == OK ? 0 : 1;
}

int app_print_info(const String &p_path) {
	Package pkg;
	if (pkg.open(p_path) != OK) {
		return 1;
	}
	print_line(JSON::stringify(pkg.get_header().to_dict(), "  "));
	const std::vector<String> &files = pkg.get_files();
	for (size_t i = 0; i < files.size(); i++) {
		print_line("  " + files[i]);
	}
	return 0;
}
