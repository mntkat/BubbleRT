// BubbleRT tests: the core (Variant, containers, Object, ClassDB, signals, JSON), the
// packaging code, the Lua bindings (tests/lua/*.lua) and building and running the sample
// projects in tests/projects.
//
//   bubblert_tests <path to the tests folder>

#include "../BubbleRT/core/class_db.h"
#include "../BubbleRT/core/engine.h"
#include "../BubbleRT/extension/native_extension.h"
#include "../BubbleRT/core/json.h"
#include "../BubbleRT/core/message_queue.h"
#include "../BubbleRT/core/ref_counted.h"
#include "../BubbleRT/core/register_core_types.h"
#include "../BubbleRT/scene/register_scene_types.h"
#include "../BubbleRT/core/string_utils.h"
#include "../BubbleRT/io/io_zip.h"
#include "../BubbleRT/project/app.h"
#include "../BubbleRT/project/fizzle_host.h"
#include "../BubbleRT/project/fs.h"
#include "../BubbleRT/project/msgpack.h"
#include "../BubbleRT/project/package.h"
#include "../BubbleRT/project/project.h"
#include "../BubbleRT/project/zip.h"
#include "../BubbleRT/script/lua_runtime.h"

#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
#define SAMPLE_PKG "libsample_pkg.dylib"
#elif defined(__EMSCRIPTEN__) || defined(__3DS__)
#define SAMPLE_PKG "sample_pkg.static" // It is linked in; the file only says so.
#else
#define SAMPLE_PKG "sample_pkg.dll"
#endif

static int checks = 0, failures = 0;

static void set_env(const char *p_name, const String &p_value) {
#ifdef _WIN32
	_putenv((String(p_name) + "=" + p_value).c_str());
#else
	setenv(p_name, p_value.c_str(), 1);
#endif
}

#define CHECK(m_cond)                                                          \
	do {                                                                       \
		checks++;                                                              \
		if (!(m_cond)) {                                                       \
			failures++;                                                        \
			printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #m_cond);         \
		}                                                                      \
	} while (0)

#define CHECK_EQ(m_a, m_b)                                                                         \
	do {                                                                                           \
		checks++;                                                                                  \
		Variant _a = (m_a), _b = (m_b);                                                            \
		if (!(_a == _b)) {                                                                         \
			failures++;                                                                            \
			printf("FAILED %s:%d: %s == %s (%s vs %s)\n", __FILE__, __LINE__, #m_a, #m_b,          \
					_a.stringify().c_str(), _b.stringify().c_str());                               \
		}                                                                                          \
	} while (0)

// Test classes

class TestNode : public Object {
	FZCLASS(TestNode, Object)
	int health;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_health", "health"), &TestNode::set_health);
		ClassDB::bind_method(D_METHOD("get_health"), &TestNode::get_health);
		ClassDB::bind_method(D_METHOD("add", "a", "b"), &TestNode::add, DEFVAL(10));
		ClassDB::bind_method(D_METHOD("hurt", "amount"), &TestNode::hurt);
		ClassDB::bind_method(D_METHOD("greet", "name"), &TestNode::greet);
		ClassDB::bind_static_method("TestNode", D_METHOD("twice", "x"), &TestNode::twice);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "health"), "set_health", "get_health");
		ADD_SIGNAL(MethodInfo("died", PropertyInfo(Variant::INT, "overkill")));
		BIND_CONSTANT(MAX_HEALTH);
	}

public:
	enum { MAX_HEALTH = 100 };
	static int live;
	TestNode() :
			health(MAX_HEALTH) { live++; }
	~TestNode() { live--; }
	void set_health(int p_health) { health = p_health; }
	int get_health() const { return health; }
	int add(int a, int b) const { return a + b; }
	String greet(const String &p_name) { return "hello " + p_name; }
	void hurt(int p_amount) {
		health -= p_amount;
		if (health <= 0) {
			emit_signal("died", -health);
		}
	}
	static int twice(int x) { return x * 2; }
};

int TestNode::live = 0;

class TestRes : public RefCounted {
	FZCLASS(TestRes, RefCounted)

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("get_value"), &TestRes::get_value);
		ClassDB::bind_method(D_METHOD("set_value", "value"), &TestRes::set_value);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "value"), "set_value", "get_value");
	}

public:
	static int live;
	String value;
	TestRes() { live++; }
	~TestRes() { live--; }
	String get_value() const { return value; }
	void set_value(const String &p_value) { value = p_value; }
};

int TestRes::live = 0;

class Counter : public Object {
	FZCLASS(Counter, Object)

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("on_died", "overkill"), &Counter::on_died);
	}

public:
	int count, last;
	Counter() :
			count(0), last(0) {}
	void on_died(int p_overkill) {
		count++;
		last = p_overkill;
	}
};

// C++ tests

static void test_variant() {
	CHECK_EQ(Variant(5).get_type(), (int64_t)Variant::INT);
	CHECK_EQ(Variant(2.5).get_type(), (int64_t)Variant::FLOAT);
	CHECK_EQ(Variant("x").get_type(), (int64_t)Variant::STRING);
	CHECK(Variant(3) == Variant(3.0));
	CHECK(Variant(1) < Variant(2));
	CHECK_EQ(Variant(42).as_string(), "42");
	CHECK_EQ(Variant("12").as_int(), 12);
	CHECK_EQ(Variant(1.5).stringify(), "1.5");
	CHECK_EQ(Variant(Vector2(1, 2)).as_vector2().y, 2.0);
	CHECK(Variant().get_type() == Variant::NIL);
	CHECK(!Variant().as_bool());
	CHECK_EQ(Variant::get_type_name(Variant::DICTIONARY), "Dictionary");
	CHECK_EQ((int64_t)Variant::OBJECT, 24);
	CHECK_EQ((int64_t)Variant::ARRAY, 28);
}

static void test_containers() {
	Array a;
	a.push_back(3);
	a.push_back(1);
	a.push_back(2);
	a.sort();
	CHECK_EQ(a[0], 1);
	CHECK_EQ(a.size(), 3);
	Array b = a; // Shared.
	b.push_back(9);
	CHECK_EQ(a.size(), 4);
	Array c = a.duplicate();
	c.push_back(1);
	CHECK_EQ(a.size(), 4);
	CHECK_EQ(Variant(a).stringify(), "[1, 2, 3, 9]");

	Dictionary d;
	d["b"] = 2;
	d["a"] = 1;
	CHECK_EQ(d.get_key_at_index(0), "b"); // Insertion order.
	CHECK_EQ(d["a"], 1);
	CHECK(d.has("b"));
	d.erase("b");
	CHECK_EQ(d.size(), 1);
	CHECK_EQ(Variant(d).stringify(), "{ \"a\": 1 }");
}

static void test_object() {
	CHECK(ClassDB::class_exists("TestNode"));
	CHECK(ClassDB::is_parent_class("TestNode", "Object"));
	TestNode *n = memnew(TestNode);
	CHECK_EQ(n->get_class(), "TestNode");
	CHECK(n->is_class("Object"));
	CHECK_EQ(n->get("health"), 100);
	n->set("health", 50);
	CHECK_EQ(n->get_health(), 50);
	CHECK_EQ(n->call("add", 2, 3), 5);
	CHECK_EQ(n->call("add", 2), 12); // Default argument.
	CHECK_EQ(n->call("greet", "bob"), "hello bob");
	CHECK_EQ(ClassDB::get_integer_constant("TestNode", "MAX_HEALTH"), 100);
	CallError ce;
	const Variant arg(21);
	const Variant *args[1] = { &arg };
	CHECK_EQ(ClassDB::class_call_static("TestNode", "twice", args, 1, ce), 42);
	n->set_meta("tag", "x");
	CHECK_EQ(n->get_meta("tag"), "x");

	Counter *c = memnew(Counter);
	n->connect("died", Callable(c, "on_died"));
	n->call("hurt", 60);
	CHECK_EQ(c->count, 1);
	CHECK_EQ(c->last, 10);

	// A freed target is skipped.
	ObjectID cid = c->get_instance_id();
	memdelete(c);
	CHECK(ObjectDB::get_instance(cid) == NULL);
	n->hurt(1);

	// Deferred calls.
	Array dargs;
	dargs.push_back(7);
	Callable(n, "set_health").call_deferredv(dargs);
	CHECK_EQ(n->get_health(), -11);
	MessageQueue::flush();
	CHECK_EQ(n->get_health(), 7);

	// Bound callables.
	Callable add = Callable(n, "add").bind(100);
	CHECK_EQ(add.call(1), 101);

	ObjectID id = n->get_instance_id();
	memdelete(n);
	CHECK(ObjectDB::get_instance(id) == NULL);
	CHECK_EQ(TestNode::live, 0);

	{
		Ref<TestRes> r = Ref<TestRes>(memnew(TestRes));
		r->set("value", "v");
		Variant v = r;
		CHECK_EQ(r->get_reference_count(), 2);
		CHECK_EQ(v.as_object()->get("value"), "v");
	}
	CHECK_EQ(TestRes::live, 0);
}

static void test_json() {
	Variant v = JSON::parse_string("{\"a\": [1, 2.5, \"x\\u00e9\", true, null], \"b\": {}}");
	CHECK(v.get_type() == Variant::DICTIONARY);
	Dictionary d = v.as_dictionary();
	Array a = d["a"].as_array();
	CHECK_EQ(a[0].get_type(), (int64_t)Variant::INT);
	CHECK_EQ(a[1], 2.5);
	CHECK_EQ(a[2], "x\xc3\xa9");
	CHECK_EQ(JSON::stringify(v), "{\"a\":[1,2.5,\"x\xc3\xa9\",true,null],\"b\":{}}");
	Variant bad;
	CHECK(JSON::parse("{\"a\":", bad) != OK);
}

static void test_zip_and_msgpack(const String &p_tmp) {
	ZipWriter w;
	w.add("a.txt", "hello");
	w.add("dir/b.bin", String("\0\1\2", 3));
	String path = p_tmp + "/test.zip";
	CHECK(w.save(path) == OK);
	ZipReader r;
	CHECK(r.open(path) == OK);
	String data;
	CHECK(r.read("dir/b.bin", data) == OK);
	CHECK(data == String("\0\1\2", 3));
	CHECK(r.read("a.txt", data) == OK && data == "hello");
	CHECK(r.read("nope", data) == ERR_FILE_NOT_FOUND);
	CHECK_EQ((int64_t)r.get_files().size(), 2);
	CHECK_EQ((int64_t)crc32("123456789", 9), (int64_t)0xCBF43926u);

	Dictionary d;
	d["a"] = 1;
	d["b"] = -200;
	CHECK(msgpack_encode(d) == String("\x82\xa1" "a\x01\xa1" "b\xd1\xff\x38", 9));
	CHECK(msgpack_encode(Variant(1.0)) == String("\xcb\x3f\xf0\0\0\0\0\0\0", 9));

	Array items;
	items.push_back(d);
	items.push_back(Variant());
	items.push_back(true);
	items.push_back(-1.5);
	items.push_back((int64_t)-5000000000LL);
	items.push_back((int64_t)3000000000LL);
	items.push_back(String(300, 'x'));
	Array many;
	for (int i = 0; i < 70000; i++) {
		many.push_back(i);
	}
	items.push_back(many);
	String packed = msgpack_encode(items);
	Variant back;
	CHECK(msgpack_decode(packed, back) == OK);
	CHECK(msgpack_encode(back) == packed);
	CHECK_EQ((int64_t)back.as_array().size(), 8);
	CHECK(msgpack_decode(String("\xca\x3f\x80\0\0", 5), back) == OK && back == Variant(1.0));
	// Data that is cut short, has something after it, claims to be huge or is nested without end.
	for (int i = 0; i < 40; i++) {
		CHECK(msgpack_decode(packed.substr(0, i), back) != OK);
	}
	CHECK(msgpack_decode(packed + "x", back) != OK);
	CHECK(msgpack_decode(String("\xdd\xff\xff\xff\xff", 5), back) != OK);
	CHECK(msgpack_decode(String("\xdb\xff\xff\xff\xff" "a", 6), back) != OK);
	CHECK(msgpack_decode(String(100000, '\x91'), back) != OK);
}

// Lua tests

static int run_lua_tests(const String &p_dir) {
	std::vector<String> files;
	fs_list_files(p_dir, files);
	int failed = 0;
	for (size_t i = 0; i < files.size(); i++) {
		if (!str_ends_with(files[i], ".lua")) {
			continue;
		}
		LuaRuntime rt;
		rt.init();
		checks++;
		Error err = rt.do_file(p_dir + "/" + files[i]);
		MessageQueue::flush();
		rt.close();
		if (err != OK) {
			failures++;
			failed++;
			printf("FAILED lua test %s\n", files[i].c_str());
		} else {
			printf("ok   lua test %s\n", files[i].c_str());
		}
	}
	return failed;
}

// Native extension tests

static void test_extension_config() {
	NativeExtensionConfig c;
	String msg;
#ifdef __APPLE__
#define THIS_OS "macos"
#define OTHER_OS "windows"
#elif defined(__EMSCRIPTEN__)
#define THIS_OS "web"
#define OTHER_OS "windows"
#elif defined(__3DS__)
#define THIS_OS "3ds"
#define OTHER_OS "windows"
#else
#define THIS_OS "windows"
#define OTHER_OS "macos"
#endif
	std::vector<String> tags;
	NativeExtensionConfig::get_features(tags);
	CHECK(tags.size() == 3 && tags[0] == THIS_OS);
	const char *arch = tags[1].c_str();
	CHECK(c.parse(vformat("; comment\n[configuration]\nentry_symbol = \"init\"\ncompatibility_minimum = \"1.0\"\n"
				  "[libraries]\n" THIS_OS " = \"any.lib\"\n" OTHER_OS ".%s = \"other.lib\"\nlinux.x86_64 = \"libx.so\"\n"
				  THIS_OS ".%s = \"this.lib\"\n" THIS_OS ".mips = \"mips.lib\"\n"
				  "[dependencies]\n" THIS_OS " = [\"a.lib\", \"b.lib\"]\n", arch, arch),
				  msg) == OK);
	CHECK_EQ(c.entry_symbol, "init");
	CHECK_EQ(c.compatibility_minimum, "1.0");
	CHECK_EQ(c.library, "this.lib"); // the best-matching tags win
	CHECK_EQ((int)c.dependencies.size(), 2);
	CHECK_EQ(c.dependencies[1], "b.lib");

	NativeExtensionConfig none;
	CHECK(none.parse("[configuration]\nentry_symbol = \"init\"\n[libraries]\nlinux = \"x.so\"\n", msg) == OK);
	CHECK(none.library.empty());
	NativeExtensionConfig bad;
	CHECK(bad.parse("[libraries]\n" THIS_OS " = \"x.lib\"\n", msg) == ERR_PARSE_ERROR); // no entry_symbol
	CHECK(bad.parse("[configuration\n", msg) == ERR_PARSE_ERROR);
}

static int sample_live() {
	CallError err;
	return (int)ClassDB::class_call_static("SampleCounter", "live_count", NULL, 0, err).as_int();
}

// The sample extension, loaded as an installed extension by main().
static void test_extension_classes() {
	CHECK(ClassDB::class_exists("SampleCounter"));
	CHECK(ClassDB::is_extension_class("SampleCounter"));
	CHECK(!ClassDB::is_extension_class("RefCounted"));
	CHECK_EQ(ClassDB::get_parent_class("SampleCounter"), StringName("RefCounted"));
	CHECK(ClassDB::can_instantiate("SampleCounter"));
	int live = sample_live(); // the SampleService singleton is one

	{
		Ref<RefCounted> c = Ref<RefCounted>(Object::cast_to<RefCounted>(ClassDB::instantiate("SampleCounter")));
		CHECK(c.is_valid());
		CHECK_EQ(c->get_class(), "SampleCounter");
		CHECK_EQ(c->get_native_class_name(), StringName("RefCounted"));
		CHECK(c->is_class("RefCounted"));
		CHECK(c->get_extension_instance() != NULL);
		CHECK_EQ(sample_live(), live + 1);
		CHECK_EQ(c->call("add"), 1); // default argument
		CHECK_EQ(c->call("add", 5), 6);
		CHECK_EQ(c->call("add", 1000), 100); // capped at MAX_VALUE
		CHECK_EQ(c->get("value"), 100);
		c->set("value", 3);
		CHECK_EQ(c->call("get_value"), 3);
		CHECK_EQ(c->to_string(), "<SampleCounter 3>");
		CHECK(c->has_method("greet"));
		CHECK_EQ(c->call("greet", "Ann"), "Hello, Ann from SampleCounter");
		CHECK_EQ(c->call("sum", 1, 2.5), 3.5);
		CHECK_EQ(c->call("make_list", 3).as_array().size(), 3);
		Dictionary d = c->call("to_dictionary").as_dictionary();
		CHECK_EQ(d.get("value"), 3);
		CHECK_EQ(c->call("count_keys", d), 2);

		// argument checks: types given at registration, and the extension's own (sum)
		CallError err;
		Variant text("x");
		const Variant *args[1] = { &text };
		c->callp("add", args, 1, err);
		CHECK_EQ((int)err.error, (int)CallError::CALL_ERROR_INVALID_ARGUMENT);
		c->callp("sum", args, 1, err);
		CHECK_EQ((int)err.error, (int)CallError::CALL_ERROR_INVALID_ARGUMENT);
		c->callp("get_value", args, 1, err);
		CHECK_EQ((int)err.error, (int)CallError::CALL_ERROR_TOO_MANY_ARGUMENTS);

		// static methods, constants, signals
		Variant x(21);
		const Variant *xa[1] = { &x };
		CHECK_EQ(ClassDB::class_call_static("SampleCounter", "twice", xa, 1, err), 42);
		CHECK_EQ(ClassDB::get_integer_constant("SampleCounter", "MAX_VALUE"), 100);
		CHECK_EQ(ClassDB::get_integer_constant("SampleCounter", "MODE_DOWN"), 1);
		CHECK(ClassDB::has_signal("SampleCounter", "changed"));
		TestNode *node = memnew(TestNode);
		CHECK(c->connect("changed", Callable(node, "set_health")) == OK);
		c->call("set_value", 42);
		CHECK_EQ(node->call("get_health"), 42);

		// objects in and out
		Ref<RefCounted> other = Ref<RefCounted>(Object::cast_to<RefCounted>(ClassDB::instantiate("SampleCounter")));
		other->set("value", 8);
		CHECK_EQ(c->call("absorb", other), 50);
		CHECK_EQ(c->call("call_on", other, "add", 2), 10);
		CHECK_EQ(c->call("call_on", node, "get_health", Variant()).get_type(), Variant::NIL); // wrong argument count
		memdelete(node);
	}
	CHECK_EQ(sample_live(), live); // freed with their last reference

	// a plain Object class
	Object *t = ClassDB::instantiate("SampleTally");
	CHECK(t && t->get_class() == "SampleTally");
	t->call("bump");
	CHECK_EQ(t->call("bump"), 2);
	memdelete(t);
	CHECK_EQ(sample_live(), live);

	// the singleton, and what the manager knows
	Object *service = Engine::get_singleton_object("SampleService");
	CHECK(service && service->get_class() == "SampleCounter");
	CHECK_EQ(service ? service->get("value") : Variant(), 7);
	Array loaded = NativeExtensionManager::get_loaded_extensions();
	CHECK_EQ(loaded.size(), 1);
	Ref<NativeExtension> ext = NativeExtensionManager::get_extension(loaded.get(0).as_string());
	CHECK(ext.is_valid() && ext->is_loaded());
	CHECK_EQ(ext->get_initialization_level(), (int)FZ_INITIALIZATION_SCRIPT);
	CHECK(ext->get_class_list().has("SampleTally"));

	// an extension class cannot extend another one (expected ERROR print)
	struct Dummy : public ObjectExtension {
		void *create_instance(Object *) { return NULL; }
		void free_instance(void *) {}
	} dummy;
	CHECK(ClassDB::register_extension_class("Bad", "SampleCounter", &dummy, false) == ERR_INVALID_PARAMETER);
	CHECK(!ClassDB::class_exists("Bad"));
	printf("ok   native extension tests\n");
}

static void copy_tree(const String &p_from, const String &p_to) {
	std::vector<String> files;
	fs_list_files(p_from, files);
	for (size_t i = 0; i < files.size(); i++) {
		String data;
		fs_make_dir(path_get_base_dir(p_to + "/" + files[i]));
		if (fs_read_file(p_from + "/" + files[i], data)) {
			fs_write_file(p_to + "/" + files[i], data);
		}
	}
}

// IoInterface tests

static void test_io(const String &p_tmp) {
	String root = p_tmp + "/io";
	fs_remove_dir(root);
	fs_make_dir(root + "/sub");
	fs_write_file(root + "/a.txt", "alpha");
	fs_write_file(root + "/sub/b.lua", "return 1");

	Ref<IoManager> io = Ref<IoManager>(memnew(IoManager));
	io->register_path(root, "data://");
	String text;
	CHECK(io->load_text("data://a.txt", text) && text == "alpha");
	CHECK(io->file_exists("data://sub/b.lua"));
	CHECK(!io->file_exists("data://nope.txt"));
	CHECK(!io->file_exists("other://a.txt"));
	CHECK(io->save_text("data://new.txt", "beta") == OK);
	CHECK(fs_read_file(root + "/new.txt", text) && text == "beta");
	CHECK_EQ(io->create_directory("data://made"), 0);
	CHECK_EQ(io->create_directory("data://made"), 2);
	CHECK(io->directory_exists("data://made"));
	io->delete_directory("data://made");
	CHECK(!io->directory_exists("data://made"));
	io->move_file("data://new.txt", "data://moved.txt");
	CHECK(io->file_exists("data://moved.txt") && !io->file_exists("data://new.txt"));

	Array all = io->get_file_list("data://", "", true);
	CHECK_EQ(Variant(all).stringify(), "[\"data://a.txt\", \"data://moved.txt\", \"data://sub/b.lua\"]");
	CHECK_EQ(Variant(io->get_file_list("data://", ".lua", true)).stringify(), "[\"data://sub/b.lua\"]");
	CHECK_EQ(Variant(io->get_file_list("data://", "/", false)).stringify(), "[\"data://sub/\"]");
	CHECK_EQ(io->get_full_path("data://a.txt"), root + "/a.txt");
	CHECK_EQ(Variant(io->get_path_urls()).stringify(), "[\"data://\"]");
	CHECK(io->get_io_interface("data://").is_valid());

	// The bound methods, by Sunaba's names.
	CHECK_EQ(io->call("LoadText", "data://a.txt"), "alpha");
	CHECK(io->call("LoadText", "data://missing").get_type() == Variant::NIL);
	CHECK_EQ(io->get("PathUrl"), "ioInterfaceMulti://");

	// A package as a VirtualIo.
	ZipWriter w;
	w.add("main.lua", "print(1)");
	w.add("lib/x.lua", "return 2");
	w.add("filesystem.json", "{\"folders\":[{\"name\":\"lib\",\"path\":\"lib\",\"folders\":[],\"files\":[{\"name\":\"x.lua\",\"path\":\"lib/x.lua\"}]}],\"files\":[{\"name\":\"main.lua\",\"path\":\"main.lua\"}]}");
	CHECK(w.save(p_tmp + "/io.fzl") == OK);
	Ref<IoInterfaceZip> zip = Ref<IoInterfaceZip>(memnew(IoInterfaceZip));
	CHECK(zip->load_from_path(p_tmp + "/io.fzl", "pkg://") == OK);
	io->register_interface(zip);
	CHECK(io->load_text("pkg://lib/x.lua", text) && text == "return 2");
	CHECK(io->file_exists("pkg://main.lua"));
	CHECK(io->is_virtual_path("pkg://main.lua"));
	CHECK(!io->is_virtual_path("data://a.txt"));
	CHECK(io->directory_exists("pkg://lib"));
	CHECK_EQ(Variant(io->get_file_list("pkg://", "", true)).stringify(), "[\"pkg://lib/x.lua\", \"pkg://main.lua\"]");
	CHECK_EQ(Variant(io->get_file_list("pkg://lib", "", true)).stringify(), "[\"pkg://lib/x.lua\"]");
	CHECK(io->save_text("pkg://new.txt", "x") != OK); // Packages are read-only.
	String temp = io->get_file_path("pkg://lib/x.lua");
	CHECK(fs_read_file(temp, text) && text == "return 2");
	fs_remove_file(temp);
	io->unregister_interface(zip);
	CHECK(!io->file_exists("pkg://main.lua"));
	CHECK(zip->load_from_path(p_tmp + "/io.txt", "x://") != OK);
}

// Project tests

static String build_project(const String &p_dir, const String &p_name, const String &p_tmp) {
	ProjectBuilder b;
	b.set_verbose(false);
	String out;
	checks++;
	if (b.build(p_dir + "/" + p_name + "/" + p_name + ".fzproj", p_tmp + "/" + p_name, &out) != OK) {
		failures++;
		printf("FAILED building project %s\n", p_name.c_str());
		return String();
	}
	return out;
}

static void test_project(const String &p_dir, const String &p_name, const String &p_tmp, bool p_needs_fizzle,
		const std::vector<String> &p_libs = std::vector<String>()) {
	if (p_needs_fizzle && fizzle_find_compiler().empty()) {
		printf("skip project %s (no fizzle.lua next to the tests)\n", p_name.c_str());
		return;
	}
	String out = build_project(p_dir, p_name, p_tmp);
	if (out.empty()) {
		return;
	}
	Package pkg;
	CHECK(pkg.open(out) == OK);
	CHECK(pkg.has_file("header.json"));
	CHECK(pkg.has_file("filesystem.json"));
	CHECK(pkg.has_file(pkg.get_header().luabin));
	CHECK(pkg.get_header().is_app());

	// Run it as BubbleRT does: the app writes its result to the global `result`.
	AppHost host;
	checks++;
	Error err = host.load(out, p_libs);
	if (err == OK) {
		err = host.run(std::vector<String>());
	}
	if (err != OK) {
		failures++;
		printf("FAILED running project %s\n", p_name.c_str());
	} else {
		CHECK_EQ(host.get_runtime().get_global("result"), "ok");
		printf("ok   project %s -> %s\n", p_name.c_str(), out.c_str());
	}
}

// fizzle_run_compiled: the compiler only runs when something changed.
static bool read_map(void *p_userdata, const String &p_path, String &r_data) {
	std::map<String, String> &files = *static_cast<std::map<String, String> *>(p_userdata);
	if (!files.count(p_path)) {
		return false;
	}
	r_data = files[p_path];
	return true;
}

static String run_compiled(std::map<String, String> &p_files, const String &p_compiler, const String &p_dir) {
	LuaRuntime rt;
	CHECK(rt.init());
	rt.set_file_reader(read_map, &p_files);
	if (fizzle_run_compiled(rt, p_compiler, "app://Main.fz", p_dir) != OK) {
		return "failed";
	}
	return rt.get_global("result").as_string();
}

static void test_compiled(const String &p_tmp) {
	String compiler = fizzle_find_compiler();
	if (compiler.empty()) {
		printf("skip compiled programs (no fizzle.lua next to the tests)\n");
		return;
	}
	String dir = p_tmp + "/compiled";
	fs_remove_dir(dir);
	std::map<String, String> files;
	files["app://Main.fz"] = "#import \"Part.fz\"\nvar host := require(\"host\");\nhost.done(part());\n";
	files["host.lua"] = "return { done = function(value) result = value end }";
	files["app://Part.fz"] = "func part() : String { return \"one\"; }\n";
	CHECK_EQ(run_compiled(files, compiler, dir), "one");
	std::vector<String> made;
	fs_list_files(dir, made);
	CHECK_EQ((int)made.size(), 1);
	if (made.size() != 1) {
		return;
	}
	// What is there is used: this one says something else.
	String path = dir + "/" + made[0], data;
	CHECK(fs_read_file(path, data));
	String changed = str_replace(data, "\"one\"", "\"two\"");
	CHECK(changed != data);
	fs_write_file(path, changed);
	CHECK_EQ(run_compiled(files, compiler, dir), "two");
	// Not when an imported file is another one, or when the end is missing.
	files["app://Part.fz"] = "func part() : String { return \"three\"; }\n";
	CHECK_EQ(run_compiled(files, compiler, dir), "three");
	CHECK(fs_read_file(path, data));
	fs_write_file(path, data.substr(0, data.size() - 5));
	CHECK_EQ(run_compiled(files, compiler, dir), "three");
	String again;
	CHECK(fs_read_file(path, again) && again == data);
	printf("ok   compiled programs\n");
}

// scriptdir: only scripts are packed from it, over the assets.
static void test_source_dir(const String &p_dir, const String &p_tmp) {
	String out = build_project(p_dir, "hello_src_lua", p_tmp);
	Package pkg;
	CHECK(pkg.open(out) == OK);
	CHECK(pkg.has_file("main.lua"));
	CHECK(pkg.has_file("lib/util.lua"));
	CHECK(pkg.has_file("data.txt"));
	CHECK(!pkg.has_file("notes.txt"));
	CHECK(!pkg.has_file("src/main.lua"));
	CHECK_EQ((int)pkg.get_files().size(), 5); // With header.json and filesystem.json.

	// A scriptdir that does not exist stops the build (expected ERROR print).
	String dir = p_tmp + "/projects/no_src";
	fs_make_dir(dir + "/assets");
	fs_write_file(dir + "/assets/main.lua", "");
	fs_write_file(dir + "/no_src.fzproj",
			"{\"name\": \"no_src\", \"language\": \"lua\", \"scriptdir\": \"src\", \"luabin\": \"main.lua\"}");
	ProjectBuilder b;
	b.set_verbose(false);
	CHECK(b.build(dir + "/no_src.fzproj", p_tmp + "/no_src") == ERR_FILE_NOT_FOUND);
	printf("ok   source folders\n");
}

// The classes, as JSON, for tools/gen_ui_library.py.
static void dump_api() {
	std::vector<StringName> classes;
	ClassDB::get_class_list(&classes);
	Array out;
	for (size_t i = 0; i < classes.size(); i++) {
		Dictionary c;
		c.set("name", classes[i].str());
		c.set("inherits", ClassDB::get_parent_class(classes[i]).str());
		c.set("creatable", ClassDB::can_instantiate(classes[i]));
		Array methods, properties, signals, constants;
		std::vector<MethodInfo> list;
		ClassDB::get_method_list(classes[i], &list, true);
		for (size_t m = 0; m < list.size(); m++) {
			MethodBind *bind = ClassDB::get_method(classes[i], list[m].name);
			Dictionary d = list[m].to_dict();
			d.set("static", bind->is_static());
			d.set("vararg", bind->is_vararg());
			d.set("returns", bind->has_return());
			methods.push_back(d);
		}
		std::vector<PropertyInfo> props;
		ClassDB::get_property_list(classes[i], &props, true);
		for (size_t p = 0; p < props.size(); p++) {
			properties.push_back(props[p].to_dict());
		}
		list.clear();
		ClassDB::get_signal_list(classes[i], &list, true);
		for (size_t m = 0; m < list.size(); m++) {
			signals.push_back(list[m].to_dict());
		}
		std::vector<StringName> names;
		ClassDB::get_integer_constant_list(classes[i], &names, true);
		for (size_t n = 0; n < names.size(); n++) {
			Dictionary d;
			d.set("name", names[n].str());
			d.set("value", ClassDB::get_integer_constant(classes[i], names[n]));
			constants.push_back(d);
		}
		c.set("methods", methods);
		c.set("properties", properties);
		c.set("signals", signals);
		c.set("constants", constants);
		out.push_back(c);
	}
	printf("%s\n", JSON::stringify(out, "").c_str());
}

int main(int argc, char **argv) {
	if (argc > 1 && strcmp(argv[1], "--dump-api") == 0) {
		register_core_types();
		register_io_types();
		register_scene_types();
		dump_api();
		unregister_scene_types();
		unregister_core_types();
		return 0;
	}
	String tests = argc > 1 ? str_replace(argv[1], "\\", "/") : String("tests");
	register_core_types();
	register_extension_types();
	// The sample extension, built into test_extensions next to this program, is installed.
	set_env("BUBBLERT_EXTENSIONS", fs_get_exe_dir() + "/test_extensions");
	NativeExtensionManager::load_installed();
	NativeExtensionManager::initialize_extensions(FZ_INITIALIZATION_CORE);
	register_lua_script_types();
	register_io_types();
	register_scene_types();
	NativeExtensionManager::initialize_extensions(FZ_INITIALIZATION_SCRIPT);
	ClassDB::register_class<TestNode>();
	ClassDB::register_class<TestRes>();
	ClassDB::register_class<Counter>();

	// Where the tests are may be read-only, as on a 3DS.
	String tmp = fs_get_env("BUBBLERT_TEST_OUTPUT");
	if (tmp.empty()) {
		tmp = fs_absolute(tests + "/../build/test-output");
	}
	fs_make_dir(tmp);
	// user:// for the sample apps.
	set_env("BUBBLERT_USER_DIR", tmp + "/user");

	test_variant();
	test_containers();
	test_object();
	test_json();
	test_zip_and_msgpack(tmp);
	test_extension_config();
	printf("ok   C++ tests\n");
	if (ClassDB::class_exists("SampleCounter")) {
		test_extension_classes();
	} else {
		printf("skip native extension tests (the sample extension is not in %s)\n",
				NativeExtensionManager::get_installed_dir().c_str());
	}
	run_lua_tests(tests + "/lua");
	CHECK_EQ(TestRes::live, 0); // NativeReferences released when Lua collects them.
	test_io(tmp);
	printf("ok   IoInterface tests\n");
	String lib = build_project(tests + "/projects", "hello_lib", tmp);
	test_compiled(tmp);
	test_project(tests + "/projects", "hello_lua", tmp, false, std::vector<String>(1, lib));
	test_project(tests + "/projects", "hello_fizzle", tmp, true);
	test_project(tests + "/projects", "hello_ui", tmp, true);
	test_project(tests + "/projects", "hello_scene", tmp, true);
	test_project(tests + "/projects", "hello_src", tmp, true);
	test_project(tests + "/projects", "hello_src_lua", tmp, false);
	test_source_dir(tests + "/projects", tmp);

	// An app package with its own extension: hello_ext, with the Pkg build of the sample.
	String pkg_dll = fs_get_exe_dir() + "/test_extensions/" SAMPLE_PKG;
	if (fs_file_exists(pkg_dll)) {
		String dir = tmp + "/projects";
		fs_remove_dir(dir + "/hello_ext");
		copy_tree(tests + "/projects/hello_ext", dir + "/hello_ext");
		String dll;
		fs_read_file(pkg_dll, dll);
		fs_make_dir(dir + "/hello_ext/assets/ext/bin");
		fs_write_file(dir + "/hello_ext/assets/ext/bin/" SAMPLE_PKG, dll);
		Object *orphan = NULL;
		ObjectID orphan_id;
		{
			test_project(dir, "hello_ext", tmp, false);
			// (The host has been destroyed: its extension is unloaded.)
		}
		CHECK(!ClassDB::class_exists("PkgSampleCounter"));
		CHECK(!Engine::has_singleton("PkgSampleService"));
		CHECK_EQ(NativeExtensionManager::get_loaded_extensions().size(), 1);

		// An object that outlives its extension becomes a plain object of its engine class
		// (expected WARNING print).
		{
			AppHost host;
			CHECK(host.load(build_project(dir, "hello_ext", tmp), std::vector<String>()) == OK);
			orphan = ClassDB::instantiate("PkgSampleTally");
			CHECK(orphan && orphan->get_class() == "PkgSampleTally");
			orphan_id = orphan ? orphan->get_instance_id() : ObjectID();
		}
		CHECK(ObjectDB::get_instance(orphan_id) == orphan);
		if (orphan) {
			CHECK(orphan->get_extension() == NULL);
			CHECK_EQ(orphan->get_class(), "Object");
			memdelete(orphan);
		}
		printf("ok   extension in a package\n");
	} else {
		printf("skip extension in a package (no %s)\n", pkg_dll.c_str());
	}

	CHECK_EQ(TestNode::live, 0);
	unregister_scene_types();
	NativeExtensionManager::unload_all();
	CHECK(!ClassDB::class_exists("SampleCounter"));
	unregister_core_types();
	printf("\n%d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}
