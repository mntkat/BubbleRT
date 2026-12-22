#include "node.h"

#include "class_db.h"
#include "message_queue.h"
#include "scene_tree.h"
#include "string_utils.h"

#include <algorithm>
#include <string.h>

Node::Node() :
		parent(NULL),
		tree(NULL),
		internal_mode(INTERNAL_MODE_DISABLED),
		ready_sent(false),
		processing(false),
		queued_for_deletion(false) {}

Node::~Node() {
	// NOTIFICATION_PREDELETE has taken the node out of its parent and freed its children,
	// unless the object was deleted without memdelete().
	for (size_t i = 0; i < children.size(); i++) {
		children[i]->parent = NULL;
	}
}

void Node::_notification(int p_what) {
	if (p_what == NOTIFICATION_PREDELETE) {
		if (parent) {
			parent->remove_child(this);
		} else if (tree) {
			tree->_root_deleted(this);
		}
		_free_children();
	}
}

void Node::_free_children() {
	while (!children.empty()) {
		Node *child = children.back();
		remove_child(child);
		if (!children.empty() && children.back() == child) {
			break; // remove_child() failed.
		}
		memdelete(child);
	}
}

// Names

static String clean_name(const String &p_name) {
	String s = p_name;
	for (size_t i = 0; i < s.size(); i++) {
		if (strchr("./:@%\"", s[i])) {
			s[i] = '_';
		}
	}
	return s;
}

void Node::set_name(const String &p_name) {
	String s = clean_name(p_name);
	ERR_FAIL_COND_MSG(s.empty(), "A node's name cannot be empty.");
	StringName old = name;
	name = s;
	if (parent) {
		parent->_validate_child_name(this);
	}
	if (tree && name != old) {
		emit_signal("renamed");
	}
}

bool Node::_is_name_taken(const StringName &p_name, const Node *p_except) const {
	for (size_t i = 0; i < children.size(); i++) {
		if (children[i] != p_except && children[i]->name == p_name) {
			return true;
		}
	}
	return false;
}

void Node::_validate_child_name(Node *p_child) {
	if (p_child->name.is_empty()) {
		p_child->name = p_child->get_class_name();
	}
	if (!_is_name_taken(p_child->name, p_child)) {
		return;
	}
	// "Button", "Button2", "Button3"...
	String base = p_child->name.str();
	size_t end = base.size();
	while (end > 1 && base[end - 1] >= '0' && base[end - 1] <= '9') {
		end--;
	}
	int64_t number = end < base.size() && base.size() - end < 10 ? str_to_int(base.substr(end)) : 1;
	base = base.substr(0, end);
	StringName candidate;
	do {
		candidate = base + itos(++number);
	} while (_is_name_taken(candidate, p_child));
	p_child->name = candidate;
}

// Children

void Node::_get_child_range(bool p_include_internal, int &r_from, int &r_to) const {
	r_from = 0;
	r_to = (int)children.size();
	if (p_include_internal) {
		return;
	}
	while (r_from < r_to && children[r_from]->internal_mode == INTERNAL_MODE_FRONT) {
		r_from++;
	}
	while (r_to > r_from && children[r_to - 1]->internal_mode == INTERNAL_MODE_BACK) {
		r_to--;
	}
}

void Node::add_child(Node *p_child, bool p_readable_name, int p_internal) {
	ERR_FAIL_NULL(p_child);
	ERR_FAIL_COND_MSG(p_child == this, "Can't add a node as its own child.");
	ERR_FAIL_COND_MSG(p_child->parent != NULL,
			"'" + p_child->get_name() + "' already has a parent, '" + p_child->parent->get_name() + "': use reparent().");
	ERR_FAIL_COND_MSG(p_child->tree != NULL, "A tree's root cannot be a child.");
	ERR_FAIL_COND_MSG(p_child->is_ancestor_of(this), "Can't add a node's ancestor as its child.");
	ERR_FAIL_INDEX(p_internal, 3);

	int from, to;
	_get_child_range(false, from, to);
	size_t at = p_internal == INTERNAL_MODE_FRONT ? from : (p_internal == INTERNAL_MODE_BACK ? children.size() : to);
	p_child->internal_mode = p_internal;
	_validate_child_name(p_child);
	children.insert(children.begin() + at, p_child);
	p_child->parent = this;
	p_child->notification(NOTIFICATION_PARENTED);
	ObjectID child_id = p_child->get_instance_id();
	add_child_notify(p_child);
	if (tree) {
		p_child->_set_tree(tree);
	}
	if (ObjectDB::get_instance(child_id)) {
		_child_order_changed();
	}
}

void Node::add_sibling(Node *p_sibling, bool p_readable_name) {
	ERR_FAIL_NULL(p_sibling);
	ERR_FAIL_COND_MSG(!parent, "A node without a parent cannot have siblings.");
	parent->add_child(p_sibling, p_readable_name, internal_mode);
	if (p_sibling->parent == parent && internal_mode == INTERNAL_MODE_DISABLED) {
		parent->move_child(p_sibling, get_index() + 1);
	}
}

void Node::remove_child(Node *p_child) {
	ERR_FAIL_NULL(p_child);
	ERR_FAIL_COND_MSG(p_child->parent != this, "'" + p_child->get_name() + "' is not a child of '" + get_name() + "'.");
	if (p_child->tree) {
		ObjectID id = p_child->get_instance_id();
		p_child->_set_tree(NULL);
		// A signal handler may have freed or moved it.
		if (!ObjectDB::get_instance(id) || p_child->parent != this) {
			return;
		}
	}
	remove_child_notify(p_child);
	p_child->notification(NOTIFICATION_UNPARENTED, true);
	children.erase(std::find(children.begin(), children.end(), p_child));
	p_child->parent = NULL;
	p_child->internal_mode = INTERNAL_MODE_DISABLED;
	_child_order_changed();
}

void Node::move_child(Node *p_child, int p_index) {
	ERR_FAIL_NULL(p_child);
	ERR_FAIL_COND_MSG(p_child->parent != this, "The node is not a child of '" + get_name() + "'.");
	ERR_FAIL_COND_MSG(p_child->is_internal(), "Internal children cannot be moved.");
	int from, to;
	_get_child_range(false, from, to);
	int count = to - from;
	if (p_index < 0) {
		p_index += count;
	}
	// One past the end means the end.
	if (p_index == count) {
		p_index--;
	}
	ERR_FAIL_INDEX(p_index, count);
	children.erase(std::find(children.begin(), children.end(), p_child));
	children.insert(children.begin() + from + p_index, p_child);
	move_child_notify(p_child);
	_child_order_changed();
}

void Node::reparent(Node *p_parent) {
	ERR_FAIL_NULL(p_parent);
	ERR_FAIL_COND_MSG(!parent, "The node has no parent to be moved from.");
	ERR_FAIL_COND_MSG(p_parent == this || is_ancestor_of(p_parent), "Can't move a node into itself.");
	if (p_parent == parent) {
		return;
	}
	ObjectID id = get_instance_id();
	ObjectID target = p_parent->get_instance_id();
	parent->remove_child(this);
	if (ObjectDB::get_instance(id) && ObjectDB::get_instance(target)) {
		p_parent->add_child(this);
	}
}

void Node::_child_order_changed() {
	notification(NOTIFICATION_CHILD_ORDER_CHANGED);
	emit_signal("child_order_changed");
}

int Node::get_child_count(bool p_include_internal) const {
	int from, to;
	_get_child_range(p_include_internal, from, to);
	return to - from;
}

Node *Node::get_child(int p_index, bool p_include_internal) const {
	int from, to;
	_get_child_range(p_include_internal, from, to);
	if (p_index < 0) {
		p_index += to - from;
	}
	ERR_FAIL_INDEX_V(p_index, to - from, NULL);
	return children[from + p_index];
}

Array Node::get_children(bool p_include_internal) const {
	int from, to;
	_get_child_range(p_include_internal, from, to);
	Array out;
	for (int i = from; i < to; i++) {
		out.push_back(Variant(children[i]));
	}
	return out;
}

int Node::get_index(bool p_include_internal) const {
	if (!parent) {
		return -1;
	}
	int from, to;
	parent->_get_child_range(p_include_internal, from, to);
	for (int i = from; i < to; i++) {
		if (parent->children[i] == this) {
			return i - from;
		}
	}
	return -1;
}

bool Node::is_ancestor_of(const Node *p_node) const {
	ERR_FAIL_NULL_V(p_node, false);
	for (const Node *n = p_node->parent; n; n = n->parent) {
		if (n == this) {
			return true;
		}
	}
	return false;
}

// Paths

Node *Node::get_node_or_null(const String &p_path) const {
	Node *node = const_cast<Node *>(this);
	std::vector<String> parts = str_split(p_path, "/");
	size_t i = 0;
	if (str_begins_with(p_path, "/")) {
		// "/root/...": the first part is empty and the second names the root.
		while (node->parent) {
			node = node->parent;
		}
		if (parts.size() < 2 || node->name != StringName(parts[1])) {
			return NULL;
		}
		i = 2;
	}
	for (; i < parts.size() && node; i++) {
		const String &part = parts[i];
		if (part.empty() || part == ".") {
			continue;
		}
		if (part == "..") {
			node = node->parent;
			continue;
		}
		Node *next = NULL;
		StringName wanted = part;
		for (size_t c = 0; c < node->children.size(); c++) {
			if (node->children[c]->name == wanted) {
				next = node->children[c];
				break;
			}
		}
		node = next;
	}
	return p_path.empty() ? NULL : node;
}

Node *Node::get_node(const String &p_path) const {
	Node *node = get_node_or_null(p_path);
	ERR_FAIL_COND_V_MSG(!node, NULL, "Node not found: \"" + p_path + "\" (from \"" + get_path() + "\").");
	return node;
}

String Node::get_path() const {
	String path;
	const Node *n = this;
	for (; n; n = n->parent) {
		path = path.empty() ? n->name.str() : n->name.str() + "/" + path;
	}
	return tree ? "/" + path : path;
}

static bool match_wildcards(const char *p_pattern, const char *p_text) {
	for (; *p_pattern; p_pattern++, p_text++) {
		if (*p_pattern == '*') {
			for (const char *t = p_text;; t++) {
				if (match_wildcards(p_pattern + 1, t)) {
					return true;
				}
				if (!*t) {
					return false;
				}
			}
		}
		if (!*p_text || (*p_pattern != '?' && *p_pattern != *p_text)) {
			return false;
		}
	}
	return !*p_text;
}

Node *Node::_find_child(const String &p_pattern, bool p_recursive) const {
	for (size_t i = 0; i < children.size(); i++) {
		Node *c = children[i];
		if (c->is_internal()) {
			continue;
		}
		if (match_wildcards(p_pattern.c_str(), c->name.c_str())) {
			return c;
		}
		Node *found = p_recursive ? c->_find_child(p_pattern, true) : NULL;
		if (found) {
			return found;
		}
	}
	return NULL;
}

Node *Node::find_child(const String &p_pattern, bool p_recursive) const {
	return _find_child(p_pattern, p_recursive);
}

// The tree

void Node::_child_ids(std::vector<ObjectID> &r_ids) const {
	for (size_t i = 0; i < children.size(); i++) {
		r_ids.push_back(children[i]->get_instance_id());
	}
}

void Node::_set_tree(SceneTree *p_tree) {
	ObjectID id = get_instance_id();
	if (tree) {
		_propagate_exit_tree();
	}
	if (p_tree && ObjectDB::get_instance(id)) {
		_propagate_enter_tree(p_tree);
		// With the parent not ready yet, its own _propagate_ready() reaches this node.
		if (ObjectDB::get_instance(id) && tree && (!parent || parent->ready_sent)) {
			_propagate_ready();
		}
	}
}

void Node::_propagate_enter_tree(SceneTree *p_tree) {
	tree = p_tree;
	for (size_t i = 0; i < groups.size(); i++) {
		tree->_add_to_group(groups[i], this);
	}
	if (processing) {
		tree->_add_processing(this);
	}
	ObjectID id = get_instance_id();
	notification(NOTIFICATION_ENTER_TREE);
	emit_signal("tree_entered");
	if (!ObjectDB::get_instance(id) || tree != p_tree) {
		return;
	}
	if (parent) {
		parent->emit_signal("child_entered_tree", Variant(this));
		if (!ObjectDB::get_instance(id) || tree != p_tree) {
			return;
		}
	}
	std::vector<ObjectID> ids;
	_child_ids(ids);
	for (size_t i = 0; i < ids.size(); i++) {
		Node *c = ObjectDB::get_instance<Node>(ids[i]);
		if (c && c->parent == this && !c->tree) {
			c->_propagate_enter_tree(p_tree);
		}
		if (!ObjectDB::get_instance(id) || tree != p_tree) {
			return;
		}
	}
}

void Node::_propagate_ready() {
	ObjectID id = get_instance_id();
	std::vector<ObjectID> ids;
	_child_ids(ids);
	for (size_t i = 0; i < ids.size(); i++) {
		Node *c = ObjectDB::get_instance<Node>(ids[i]);
		if (c && c->tree) {
			c->_propagate_ready();
		}
		if (!ObjectDB::get_instance(id)) {
			return;
		}
	}
	if (!ready_sent && tree) {
		ready_sent = true;
		notification(NOTIFICATION_READY);
		emit_signal("ready");
	}
}

void Node::_propagate_exit_tree() {
	ObjectID id = get_instance_id();
	std::vector<ObjectID> ids;
	_child_ids(ids);
	for (size_t i = ids.size(); i-- > 0;) {
		Node *c = ObjectDB::get_instance<Node>(ids[i]);
		if (c && c->tree) {
			c->_propagate_exit_tree();
		}
		if (!ObjectDB::get_instance(id)) {
			return;
		}
	}
	if (!tree) {
		return;
	}
	emit_signal("tree_exiting");
	if (!ObjectDB::get_instance(id) || !tree) {
		return;
	}
	notification(NOTIFICATION_EXIT_TREE, true);
	if (parent) {
		parent->emit_signal("child_exiting_tree", Variant(this));
		if (!ObjectDB::get_instance(id) || !tree) {
			return;
		}
	}
	for (size_t i = 0; i < groups.size(); i++) {
		tree->_remove_from_group(groups[i], this);
	}
	if (processing) {
		tree->_remove_processing(this);
	}
	tree = NULL;
	emit_signal("tree_exited");
}

// Groups

void Node::add_to_group(const String &p_group) {
	ERR_FAIL_COND_MSG(p_group.empty(), "A group's name cannot be empty.");
	StringName group = p_group;
	if (std::find(groups.begin(), groups.end(), group) != groups.end()) {
		return;
	}
	groups.push_back(group);
	if (tree) {
		tree->_add_to_group(group, this);
	}
}

void Node::remove_from_group(const String &p_group) {
	std::vector<StringName>::iterator it = std::find(groups.begin(), groups.end(), StringName(p_group));
	if (it == groups.end()) {
		return;
	}
	StringName group = *it;
	groups.erase(it);
	if (tree) {
		tree->_remove_from_group(group, this);
	}
}

bool Node::is_in_group(const String &p_group) const {
	return std::find(groups.begin(), groups.end(), StringName(p_group)) != groups.end();
}

Array Node::get_groups() const {
	Array out;
	for (size_t i = 0; i < groups.size(); i++) {
		out.push_back(groups[i].str());
	}
	return out;
}

// Processing

void Node::set_process(bool p_enable) {
	if (processing == p_enable) {
		return;
	}
	processing = p_enable;
	if (tree) {
		if (processing) {
			tree->_add_processing(this);
		} else {
			tree->_remove_processing(this);
		}
	}
}

double Node::get_process_delta_time() const {
	return tree ? tree->get_process_delta_time() : 0;
}

void Node::propagate_notification(int p_what) {
	ObjectID id = get_instance_id();
	notification(p_what);
	if (!ObjectDB::get_instance(id)) {
		return;
	}
	std::vector<ObjectID> ids;
	_child_ids(ids);
	for (size_t i = 0; i < ids.size(); i++) {
		Node *c = ObjectDB::get_instance<Node>(ids[i]);
		if (c) {
			c->propagate_notification(p_what);
		}
	}
}

void Node::queue_free() {
	if (queued_for_deletion) {
		return;
	}
	queued_for_deletion = true;
	if (tree) {
		tree->queue_delete(this);
	} else {
		Callable(this, "free").call_deferredv(Array());
	}
}

static std::vector<Node *> &locked_nodes() {
	static std::vector<Node *> locked;
	return locked;
}

NodeLock::NodeLock(Node *p_node) :
		node(p_node) {
	locked_nodes().push_back(node);
}

NodeLock::~NodeLock() {
	locked_nodes().pop_back();
}

bool Node::is_in_use() const {
	const std::vector<Node *> &locked = locked_nodes();
	for (size_t i = 0; i < locked.size(); i++) {
		if (locked[i] == this || is_ancestor_of(locked[i])) {
			return true;
		}
	}
	return false;
}

bool Node::_free_later() {
	if (!is_in_use()) {
		return false;
	}
	queue_free();
	return true;
}

static void append_tree(const Node *p_node, int p_depth, String &r_text) {
	r_text += String(p_depth * 2, ' ') + p_node->get_name() + " (" + p_node->get_class() + ")\n";
	for (int i = 0; i < p_node->get_child_count(); i++) {
		append_tree(p_node->get_child(i), p_depth + 1, r_text);
	}
}

void Node::print_tree() const {
	String text;
	append_tree(this, 0, text);
	print_line(text.substr(0, text.size() - 1));
}

String Node::to_string() {
	return (name.is_empty() ? String() : name.str() + ":") + "<" + get_class() + "#" + uitos(get_instance_id().get()) + ">";
}

void Node::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_name", "name"), &Node::set_name);
	ClassDB::bind_method(D_METHOD("get_name"), &Node::get_name);
	ClassDB::bind_method(D_METHOD("add_child", "node", "force_readable_name", "internal"), &Node::_add_child_bind, false, 0);
	ClassDB::bind_method(D_METHOD("add_sibling", "sibling", "force_readable_name"), &Node::add_sibling, false);
	ClassDB::bind_method(D_METHOD("remove_child", "node"), &Node::remove_child);
	ClassDB::bind_method(D_METHOD("move_child", "child_node", "to_index"), &Node::move_child);
	ClassDB::bind_method(D_METHOD("reparent", "new_parent"), &Node::reparent);
	ClassDB::bind_method(D_METHOD("get_child_count", "include_internal"), &Node::get_child_count, false);
	ClassDB::bind_method(D_METHOD("get_child", "idx", "include_internal"), &Node::get_child, false);
	ClassDB::bind_method(D_METHOD("get_children", "include_internal"), &Node::get_children, false);
	ClassDB::bind_method(D_METHOD("get_parent"), &Node::get_parent);
	ClassDB::bind_method(D_METHOD("get_index", "include_internal"), &Node::get_index, false);
	ClassDB::bind_method(D_METHOD("is_ancestor_of", "node"), &Node::is_ancestor_of);
	ClassDB::bind_method(D_METHOD("get_node", "path"), &Node::get_node);
	ClassDB::bind_method(D_METHOD("get_node_or_null", "path"), &Node::get_node_or_null);
	ClassDB::bind_method(D_METHOD("has_node", "path"), &Node::has_node);
	ClassDB::bind_method(D_METHOD("get_path"), &Node::_get_path_bind);
	ClassDB::bind_method(D_METHOD("find_child", "pattern", "recursive"), &Node::find_child, true);
	ClassDB::bind_method(D_METHOD("is_inside_tree"), &Node::is_inside_tree);
	ClassDB::bind_method(D_METHOD("get_tree"), &Node::get_tree);
	ClassDB::bind_method(D_METHOD("is_node_ready"), &Node::is_node_ready);
	ClassDB::bind_method(D_METHOD("request_ready"), &Node::request_ready);
	ClassDB::bind_method(D_METHOD("add_to_group", "group"), &Node::add_to_group);
	ClassDB::bind_method(D_METHOD("remove_from_group", "group"), &Node::remove_from_group);
	ClassDB::bind_method(D_METHOD("is_in_group", "group"), &Node::is_in_group);
	ClassDB::bind_method(D_METHOD("get_groups"), &Node::get_groups);
	ClassDB::bind_method(D_METHOD("set_process", "enable"), &Node::set_process);
	ClassDB::bind_method(D_METHOD("is_processing"), &Node::is_processing);
	ClassDB::bind_method(D_METHOD("get_process_delta_time"), &Node::get_process_delta_time);
	ClassDB::bind_method(D_METHOD("propagate_notification", "what"), &Node::propagate_notification);
	ClassDB::bind_method(D_METHOD("queue_free"), &Node::queue_free);
	ClassDB::bind_method(D_METHOD("is_queued_for_deletion"), &Node::is_queued_for_deletion);
	ClassDB::bind_method(D_METHOD("print_tree"), &Node::print_tree);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name"), "set_name", "get_name");

	ADD_SIGNAL(MethodInfo("ready"));
	ADD_SIGNAL(MethodInfo("renamed"));
	ADD_SIGNAL(MethodInfo("tree_entered"));
	ADD_SIGNAL(MethodInfo("tree_exiting"));
	ADD_SIGNAL(MethodInfo("tree_exited"));
	ADD_SIGNAL(MethodInfo("child_order_changed"));
	ADD_SIGNAL(MethodInfo("child_entered_tree", PropertyInfo(Variant::OBJECT, "node")));
	ADD_SIGNAL(MethodInfo("child_exiting_tree", PropertyInfo(Variant::OBJECT, "node")));

	BIND_CONSTANT(NOTIFICATION_ENTER_TREE);
	BIND_CONSTANT(NOTIFICATION_EXIT_TREE);
	BIND_CONSTANT(NOTIFICATION_READY);
	BIND_CONSTANT(NOTIFICATION_PROCESS);
	BIND_CONSTANT(NOTIFICATION_PARENTED);
	BIND_CONSTANT(NOTIFICATION_UNPARENTED);
	BIND_ENUM_CONSTANT(InternalMode, INTERNAL_MODE_DISABLED);
	BIND_ENUM_CONSTANT(InternalMode, INTERNAL_MODE_FRONT);
	BIND_ENUM_CONSTANT(InternalMode, INTERNAL_MODE_BACK);
}
