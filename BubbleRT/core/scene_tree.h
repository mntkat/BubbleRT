// scene_tree.h - SceneTree, the main loop that runs a tree of nodes, as in Godot.
//
// It is reference counted here, so a script that drops its tree frees the nodes in it. The
// root is a Window when the UI classes are registered (see scene/window.h), else a plain Node.
#ifndef FZ_SCENE_TREE_H
#define FZ_SCENE_TREE_H

#include "node.h"
#include "ref_counted.h"

#include <vector>

class SceneTree : public RefCounted {
	FZCLASS(SceneTree, RefCounted)

	friend class Node;

	Node *root;
	OrderedHashMap<StringName, std::vector<ObjectID> > groups;
	std::vector<ObjectID> processing;
	std::vector<ObjectID> delete_queue;
	double delta;
	int64_t frame;
	bool quitting;
	int exit_code;

	void _add_to_group(const StringName &p_group, Node *p_node);
	void _remove_from_group(const StringName &p_group, Node *p_node);
	void _add_processing(Node *p_node);
	void _remove_processing(Node *p_node);
	void _root_deleted(Node *p_root);
	void _flush_delete_queue();
	Variant _call_group_bind(const Variant **p_args, int p_argcount, CallError &r_error);

protected:
	static void _bind_methods();

public:
	SceneTree();
	virtual ~SceneTree();

	Node *get_root() const { return root; }
	double get_process_delta_time() const { return delta; }
	int64_t get_frame() const { return frame; }
	bool has_processing_nodes() const { return !processing.empty(); }

	// Runs one frame: the root's events, deferred calls, processing, queued deletions, then
	// the root's layout and drawing. Returns true once quit() has been called.
	bool process(double p_delta);
	// Runs frames until quit(), and returns the exit code.
	int run();
	void quit(int p_exit_code = 0);
	bool is_quitting() const { return quitting; }

	void queue_delete(Object *p_object);
	Array get_nodes_in_group(const String &p_group) const;
	bool has_group(const String &p_group) const;

	// Milliseconds since an arbitrary start, with fractions.
	static double get_ticks_msec();
};

#endif
