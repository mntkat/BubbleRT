// fizzle_host.h - loads the fizzle compiler (fizzle.lua, from A:\fizzle\bin) into a
// LuaRuntime, for type checking projects and running .fz apps.
#ifndef FZ_FIZZLE_HOST_H
#define FZ_FIZZLE_HOST_H

#include "../script/lua_runtime.h"

// Where fizzle.lua is: $FIZZLERT_FIZZLE, else fizzle.lua or lib/fizzle.lua next to the
// executable. Empty if none exists.
String fizzle_find_compiler();

// Loads fizzle.lua from the real file system as package.loaded.fizzle and the global `fizzle`.
bool fizzle_load(LuaRuntime &p_runtime, const String &p_compiler_path);

// Type checks p_entry and its #imports, with p_root_url ("app://") standing for p_root_dir.
// Returns false on errors; r_diagnostics gets the errors and warnings text.
bool fizzle_check(LuaRuntime &p_runtime, const String &p_entry, const String &p_root_url, const String &p_root_dir, String &r_diagnostics);

// Makes fizzle read through the runtime's file reader (fizzlert.readfile), maps p_root_url to
// the package root, maps each library root, and lets require("Name") find Name.fz.
bool fizzle_setup_for_package(LuaRuntime &p_runtime, const String &p_root_url, const std::vector<String> &p_library_roots);

// Compiles and runs p_entry (a .fz file read through the file reader).
Error fizzle_run(LuaRuntime &p_runtime, const String &p_entry);

#endif
