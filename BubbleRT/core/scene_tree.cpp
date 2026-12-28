#include "scene_tree.h"

#include "class_db.h"
#include "message_queue.h"

#include <algorithm>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif

double SceneTree::get_ticks_msec() {
#ifdef _WIN32
	LARGE_INTEGER rate, now;
	if (!QueryPerformanceFrequency(&rate) || !rate.QuadPart || !QueryPerformanceCounter(&now)) {
		return GetTickCount();
	}
	return (double)now.QuadPart * 1000.0 / (double)rate.QuadPart;
#else
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
#endif
}

SceneTree::SceneTree() :
		root(NULL), delta(0), frame(0), quitting(false), exit_code(0) {
	Object *o = ClassDB::class_exists("Window") ? ClassDB::instantiate("Window") : NULL;
	root = Object::cast_to<Node>(o);
	if (!root) {
		root = memnew(Node);
	}
	root->set_name("root");
	root->_set_tree(this);
}

static void block_signals(Node *p_node) {
	p_node->set_block_signals(true);
	for (int i = 0; i < p_node->get_child_count(true); i++) {
		block_signals(p_node->get_child(i, true));
	}
}

SceneTree::~SceneTree() {
	if (root) {
		// This may run while a script state is closing, too late to call into it.
		block_signals(root);
		Node *r = root;
		r->_set_tree(NULL);
		root = NULL;
		memdelete(r);
	}
}

void SceneTree::_root_deleted(Node *p_root) {
	if (p_root == root) {
		p_root->_set_tree(NULL);
		root = NULL;
		quitting = true;
	}
}

// Groups and processing

static void remove_id(std::vector<ObjectID> &r_ids, ObjectID p_id) {
	for (size_t i = 0; i < r_ids.size(); i++) {
		if (r_ids[i] == p_id) {
			r_ids.erase(r_ids.begin() + i);
			return;
		}
	}
}

void SceneTree::_add_to_group(const StringName &p_group, Node *p_node) {
	groups[p_group].push_back(p_node->get_instance_id());
}

void SceneTree::_remove_from_group(const StringName &p_group, Node *p_node) {
	std::vector<ObjectID> *ids = groups.getptr(p_group);
	if (ids) {
		remove_id(*ids, p_node->get_instance_id());
		if (ids->empty()) {
			groups.erase(p_group);
		}
	}
}

void SceneTree::_add_processing(Node *p_node) {
	processing.push_back(p_node->get_instance_id());
}

void SceneTree::_remove_processing(Node *p_node) {
	remove_id(processing, p_node->get_instance_id());
}

Array SceneTree::get_nodes_in_group(const String &p_group) const {
	Array out;
	const std::vector<ObjectID> *ids = groups.getptr(p_group);
	for (size_t i = 0; ids && i < ids->size(); i++) {
		out.push_back(Variant(ObjectDB::get_instance((*ids)[i])));
	}
	return out;
}

bool SceneTree::has_group(const String &p_group) const {
	return groups.has(p_group);
}

// call_group(group, method, ...)
Variant SceneTree::_call_group_bind(const Variant **p_args, int p_argcount, CallError &r_error) {
	if (p_argcount < 2) {
		r_error.error = CallError::CALL_ERROR_TOO_FEW_ARGUMENTS;
		r_error.expected = 2;
		return Variant();
	}
	r_error.error = CallError::CALL_OK;
	StringName method = p_args[1]->as_string_name();
	Array nodes = get_nodes_in_group(p_args[0]->as_string());
	for (int i = 0; i < nodes.size(); i++) {
		Object *o = nodes.get(i).as_object();
		if (o && o->has_method(method)) {
			CallError err;
			o->callp(method, p_args + 2, p_argcount - 2, err);
			if (err.error != CallError::CALL_OK) {
				ERR_PRINT("call_group: " + Variant::get_call_error_text(o, method, p_args + 2, p_argcount - 2, err));
			}
		}
	}
	return Variant();
}

// The loop

void SceneTree::queue_delete(Object *p_object) {
	ERR_FAIL_NULL(p_object);
	delete_queue.push_back(p_object->get_instance_id());
}

void SceneTree::_flush_delete_queue() {
	std::vector<ObjectID> in_use; // By a handler that runs a frame of its own.
	while (!delete_queue.empty()) {
		std::vector<ObjectID> ids;
		ids.swap(delete_queue);
		for (size_t i = 0; i < ids.size(); i++) {
			Object *o = ObjectDB::get_instance(ids[i]);
			Node *n = Object::cast_to<Node>(o);
			if (n && n->is_in_use()) {
				in_use.push_back(ids[i]);
			} else if (o) {
				memdelete(o);
			}
		}
	}
	delete_queue.swap(in_use);
}

bool SceneTree::process(double p_delta) {
	Ref<SceneTree> keep(this); // A handler may drop the last reference.
	delta = p_delta;
	if (root) {
		root->notification(Node::NOTIFICATION_FRAME_BEGIN);
	}
	MessageQueue::flush();
	emit_signal("process_frame");
	std::vector<ObjectID> ids = processing;
	for (size_t i = 0; i < ids.size(); i++) {
		Node *n = ObjectDB::get_instance<Node>(ids[i]);
		if (n && n->tree == this && n->processing) {
			n->notification(Node::NOTIFICATION_PROCESS);
		}
	}
	MessageQueue::flush();
	_flush_delete_queue();
	if (root) {
		root->notification(Node::NOTIFICATION_FRAME_END);
	}
	frame++;
	return quitting;
}

int SceneTree::run() {
	Ref<SceneTree> keep(this);
	quitting = false;
	exit_code = 0;
	double last = get_ticks_msec();
	const double frame_ms = 1000.0 / 60;
	while (!quitting) {
		double now = get_ticks_msec();
		// A long stall (a dragged window, a breakpoint) is not one giant step.
		process(fz_min((now - last) / 1000.0, 0.25));
		last = now;
		double left = frame_ms - (get_ticks_msec() - now);
		if (!quitting && left >= 1) {
			// A Window waits for events too, so input is not held up.
			if (root && root->has_method("wait_events")) {
				root->call("wait_events", (int)left);
			} else {
#ifdef _WIN32
				Sleep((DWORD)left);
#else
				usleep((useconds_t)(left * 1000));
#endif
			}
		}
	}
	return exit_code;
}

void SceneTree::quit(int p_exit_code) {
	quitting = true;
	exit_code = p_exit_code;
}

void SceneTree::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_root"), &SceneTree::get_root);
	ClassDB::bind_method(D_METHOD("get_process_delta_time"), &SceneTree::get_process_delta_time);
	ClassDB::bind_method(D_METHOD("get_frame"), &SceneTree::get_frame);
	ClassDB::bind_method(D_METHOD("process", "delta"), &SceneTree::process);
	ClassDB::bind_method(D_METHOD("run"), &SceneTree::run);
	ClassDB::bind_method(D_METHOD("quit", "exit_code"), &SceneTree::quit, 0);
	ClassDB::bind_method(D_METHOD("is_quitting"), &SceneTree::is_quitting);
	ClassDB::bind_method(D_METHOD("queue_delete", "obj"), &SceneTree::queue_delete);
	ClassDB::bind_method(D_METHOD("get_nodes_in_group", "group"), &SceneTree::get_nodes_in_group);
	ClassDB::bind_method(D_METHOD("has_group", "group"), &SceneTree::has_group);
	ClassDB::bind_vararg_method("call_group", &SceneTree::_call_group_bind);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "root"), "", "get_root");

	ADD_SIGNAL(MethodInfo("process_frame"));
}
