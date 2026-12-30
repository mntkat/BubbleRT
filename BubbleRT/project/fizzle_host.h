// fizzle_host.h - loads the fizzle compiler (fizzle.lua, from A:\fizzle\bin) into a
// LuaRuntime, for type checking projects and running .fz apps.
#ifndef FZ_FIZZLE_HOST_H
#define FZ_FIZZLE_HOST_H

#include "../script/lua_runtime.h"

// Where fizzle.lua is: $BUBBLERT_FIZZLE, else fizzle.lua or lib/fizzle.lua next to the
// executable. Empty if none exists.
String fizzle_find_compiler();

// Loads fizzle.lua from the real file system as package.loaded.fizzle and the global `fizzle`.
bool fizzle_load(LuaRuntime &p_runtime, const String &p_compiler_path);

// Type checks p_entry and its #imports, with p_root_url ("app://") standing for p_root_dir.
// Returns false on errors; r_diagnostics gets the errors and warnings text.
bool fizzle_check(LuaRuntime &p_runtime, const String &p_entry, const String &p_root_url, const String &p_root_dir, String &r_diagnostics);

// Makes fizzle read through the runtime's file reader (bubblert.readfile), so URLs such as
// "app://Main.fz" are read through the IoManager, and lets require("Name") find Name.fz.
bool fizzle_setup_for_package(LuaRuntime &p_runtime);

// Compiles and runs p_entry (a .fz file or URL read through the file reader).
Error fizzle_run(LuaRuntime &p_runtime, const String &p_entry);

// For systems too slow to compile at each start: does what fizzle_load, fizzle_setup_for_package
// and fizzle_run do, but what the compiler made of p_entry and its #imports is kept in p_dir and
// used again until one of them, or the compiler, changes. A folder "compiled" next to the
// executable is looked in first. The compiler is only loaded when it is needed.
Error fizzle_run_compiled(LuaRuntime &p_runtime, const String &p_compiler_path, const String &p_entry, const String &p_dir);

#endif
