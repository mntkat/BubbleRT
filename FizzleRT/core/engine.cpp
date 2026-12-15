#include "engine.h"

#include "hash_map.h"

static OrderedHashMap<StringName, ObjectID> &singletons() {
	static OrderedHashMap<StringName, ObjectID> map;
	return map;
}

void Engine::register_singleton(const StringName &p_name, Object *p_object) {
	ERR_FAIL_NULL(p_object);
	ERR_FAIL_COND_MSG(singletons().has(p_name), "Singleton already registered: " + p_name.str() + ".");
	singletons().insert(p_name, p_object->get_instance_id());
}

void Engine::unregister_singleton(const StringName &p_name) {
	singletons().erase(p_name);
}

bool Engine::has_singleton(const StringName &p_name) {
	return get_singleton_object(p_name) != NULL;
}

Object *Engine::get_singleton_object(const StringName &p_name) {
	const ObjectID *id = singletons().getptr(p_name);
	return id ? ObjectDB::get_instance(*id) : NULL;
}

void Engine::get_singleton_list(std::vector<StringName> *p_names) {
	singletons().get_key_list(p_names);
}

void Engine::cleanup() {
	singletons().clear();
}
