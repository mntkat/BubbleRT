// lua_runtime.h - owns a Lua 5.1 state with the BubbleRT bindings loaded.
#ifndef FZ_LUA_RUNTIME_H
#define FZ_LUA_RUNTIME_H

#include "lua_script_types.h"

class LuaRuntime {
public:
	// Reads a file for require/loadfile/dofile. Returns false if it does not exist.
	typedef bool (*FileReader)(void *p_userdata, const String &p_path, String &r_data);

private:
	lua_State *L;
	Ref<LuaStateHandle> handle;
	FileReader reader;
	void *reader_userdata;
	FZ_DISALLOW_COPY(LuaRuntime)

	static int _require_loader(lua_State *L);
	static int _loadfile(lua_State *L);
	static int _dofile(lua_State *L);
	static int _readfile(lua_State *L);
	static LuaRuntime *_get(lua_State *L);
	Error _run_loaded(int p_status);

public:
	LuaRuntime();
	~LuaRuntime();

	// Opens the standard libraries and the bindings (Variant, ArrayList, NativeObject, ...).
	bool init();
	// Drops every Lua value the engine still holds and closes the state.
	void close();
	bool is_open() const { return L != NULL; }
	lua_State *get_state() const { return L; }

	// With a reader, require("a.b") looks for "a/b.lua" then "a/b/init.lua" through it, and
	// loadfile/dofile read through it too. Without one they use the real file system.
	void set_file_reader(FileReader p_reader, void *p_userdata);
	bool read_file(const String &p_path, String &r_data) const;

	Error do_string(const String &p_code, const String &p_chunkname = "=(string)");
	Error do_buffer(const char *p_data, size_t p_size, const String &p_chunkname);
	Error do_file(const String &p_path);

	void set_global(const String &p_name, const Variant &p_value);
	Variant get_global(const String &p_name);
	// Calls the global function p_name with p_args; on a Lua error prints it, sets
	// r_error (if given) and returns null.
	Variant call_global(const String &p_name, const Array &p_args, Error *r_error = NULL);
	// Makes an engine object available to scripts as a global: a NativeReference for RefCounted
	// objects, otherwise a NativeObject.
	void bind_object(const String &p_name, Object *p_object);
};

#endif
