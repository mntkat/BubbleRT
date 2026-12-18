// engine.h - named singleton objects (services), which Lua reaches with NativeObject.getService().
#ifndef FZ_ENGINE_H
#define FZ_ENGINE_H

#include "object.h"

#include <vector>

class Engine {
public:
	static void register_singleton(const StringName &p_name, Object *p_object);
	static void unregister_singleton(const StringName &p_name);
	static bool has_singleton(const StringName &p_name);
	static Object *get_singleton_object(const StringName &p_name);
	static void get_singleton_list(std::vector<StringName> *p_names);
	static void cleanup();
};

#endif
