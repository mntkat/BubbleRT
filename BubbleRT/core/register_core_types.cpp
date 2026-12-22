#include "register_core_types.h"

#include "class_db.h"
#include "engine.h"
#include "json_object.h"
#include "message_queue.h"
#include "node.h"
#include "ref_counted.h"
#include "scene_tree.h"

void register_core_types() {
	ClassDB::register_class<Object>();
	ClassDB::register_class<RefCounted>();
	ClassDB::register_class<Json>();
	ClassDB::register_class<Node>();
	ClassDB::register_class<SceneTree>();
}

void unregister_core_types() {
	MessageQueue::clear();
	Engine::cleanup();
	ObjectDB::cleanup();
	ClassDB::cleanup();
	// StringName::cleanup() is not called: static StringNames (class names, cached method
	// names) would dangle. The OS frees the table at exit.
}
