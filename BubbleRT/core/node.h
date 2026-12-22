// node.h - Node, the building block of scenes, as in Godot: a named object with a parent and
// children. A node in a SceneTree gets notifications (enter, ready, process, exit).
//
// Nodes are not reference counted. Freeing a node frees its children; a node that is never
// given a parent must be freed by hand.
#ifndef FZ_NODE_H
#define FZ_NODE_H

#include "object.h"

#include <vector>

class SceneTree;

class Node : public Object {
	FZCLASS(Node, Object)

public:
	// Godot's numbers.
	enum {
		NOTIFICATION_ENTER_TREE = 10,
		NOTIFICATION_EXIT_TREE = 11,
		NOTIFICATION_READY = 13,
		NOTIFICATION_PROCESS = 17,
		NOTIFICATION_PARENTED = 18,
		NOTIFICATION_UNPARENTED = 19,
		NOTIFICATION_CHILD_ORDER_CHANGED = 24,
		// BubbleRT's own, sent to the tree's root around each frame.
		NOTIFICATION_FRAME_BEGIN = 9000,
		NOTIFICATION_FRAME_END = 9001
	};

	enum InternalMode {
		INTERNAL_MODE_DISABLED,
		INTERNAL_MODE_FRONT,
		INTERNAL_MODE_BACK
	};

private:
	friend class SceneTree;

	StringName name;
	Node *parent;
	SceneTree *tree;
	std::vector<Node *> children; // Front internal ones, then the ordinary, then the back.
	std::vector<StringName> groups;
	int internal_mode;
	bool ready_sent;
	bool processing;
	bool queued_for_deletion;

	void _get_child_range(bool p_include_internal, int &r_from, int &r_to) const;
	void _validate_child_name(Node *p_child);
	bool _is_name_taken(const StringName &p_name, const Node *p_except) const;
	void _propagate_enter_tree(SceneTree *p_tree);
	void _propagate_ready();
	void _propagate_exit_tree();
	void _child_order_changed();
	void _set_tree(SceneTree *p_tree);
	void _free_children();
	// Copies of the children's IDs, for loops that run user code.
	void _child_ids(std::vector<ObjectID> &r_ids) const;
	Node *_find_child(const String &p_pattern, bool p_recursive) const;

	void _add_child_bind(Node *p_child, bool p_readable, int p_internal) { add_child(p_child, p_readable, p_internal); }
	Variant _get_path_bind() const { return get_path(); }

protected:
	static void _bind_methods();
	void _notification(int p_what);

	// Called after p_child was added or before it is removed (for containers).
	virtual void add_child_notify(Node *p_child) {}
	virtual void remove_child_notify(Node *p_child) {}
	virtual void move_child_notify(Node *p_child) {}

public:
	Node();
	virtual ~Node();

	void set_name(const String &p_name);
	String get_name() const { return name.str(); }

	// Names are unique among siblings: a taken one gets a number.
	void add_child(Node *p_child, bool p_readable_name = false, int p_internal = INTERNAL_MODE_DISABLED);
	void add_sibling(Node *p_sibling, bool p_readable_name = false);
	void remove_child(Node *p_child);
	// A negative index counts from the end.
	void move_child(Node *p_child, int p_index);
	void reparent(Node *p_parent);

	int get_child_count(bool p_include_internal = false) const;
	Node *get_child(int p_index, bool p_include_internal = false) const;
	Array get_children(bool p_include_internal = false) const;
	Node *get_parent() const { return parent; }
	int get_index(bool p_include_internal = false) const;
	bool is_ancestor_of(const Node *p_node) const;
	bool is_internal() const { return internal_mode != INTERNAL_MODE_DISABLED; }

	// Paths such as "Panel/Button", "../Label" and "/root/Main".
	Node *get_node_or_null(const String &p_path) const;
	Node *get_node(const String &p_path) const; // Prints an error if there is none.
	bool has_node(const String &p_path) const { return get_node_or_null(p_path) != NULL; }
	String get_path() const;
	// The first descendant whose name matches p_pattern ('*' and '?' are wildcards).
	Node *find_child(const String &p_pattern, bool p_recursive = true) const;

	bool is_inside_tree() const { return tree != NULL; }
	SceneTree *get_tree() const { return tree; }
	bool is_node_ready() const { return ready_sent; }
	void request_ready() { ready_sent = false; }

	void add_to_group(const String &p_group);
	void remove_from_group(const String &p_group);
	bool is_in_group(const String &p_group) const;
	Array get_groups() const;

	// NOTIFICATION_PROCESS once a frame while in a tree.
	void set_process(bool p_enable);
	bool is_processing() const { return processing; }
	double get_process_delta_time() const;

	// While a NodeLock on this node or one below it exists, free() waits for the end of the frame.
	bool is_in_use() const;
	virtual bool _free_later();

	void propagate_notification(int p_what);
	// Frees the node at the end of the frame.
	void queue_free();
	bool is_queued_for_deletion() const { return queued_for_deletion; }
	void print_tree() const;
	virtual String to_string();
};

// Keeps a node that is running signal handlers from being freed by one of them.
class NodeLock {
	Node *node;
	NodeLock(const NodeLock &);
	void operator=(const NodeLock &);

public:
	explicit NodeLock(Node *p_node);
	~NodeLock();
};

#endif
