// FizzleRT tests: the core (Variant, containers, Object, ClassDB, signals, JSON), the
// packaging code, the Lua bindings (tests/lua/*.lua) and building and running the sample
// projects in tests/projects.
//
//   fizzlert_tests.exe <path to the tests folder>

#include "../FizzleRT/core/class_db.h"
#include "../FizzleRT/core/json.h"
#include "../FizzleRT/core/message_queue.h"
#include "../FizzleRT/core/ref_counted.h"
#include "../FizzleRT/core/register_core_types.h"
#include "../FizzleRT/core/string_utils.h"
#include "../FizzleRT/project/fizzle_host.h"
#include "../FizzleRT/project/fs.h"
#include "../FizzleRT/project/msgpack.h"
#include "../FizzleRT/project/package.h"
#include "../FizzleRT/project/project.h"
#include "../FizzleRT/project/zip.h"
#include "../FizzleRT/script/lua_runtime.h"

#include <stdio.h>

static int checks = 0, failures = 0;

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

// Project tests

static void test_project(const String &p_dir, const String &p_name, const String &p_tmp, bool p_needs_fizzle) {
	if (p_needs_fizzle && fizzle_find_compiler().empty()) {
		printf("skip project %s (no fizzle.lua next to the tests)\n", p_name.c_str());
		return;
	}
	ProjectBuilder b;
	b.set_verbose(false);
	String out;
	checks++;
	Error err = b.build(p_dir + "/" + p_name + "/" + p_name + ".fzproj", p_tmp + "/" + p_name, &out);
	if (err != OK) {
		failures++;
		printf("FAILED building project %s\n", p_name.c_str());
		return;
	}
	Package pkg;
	CHECK(pkg.open(out) == OK);
	CHECK(pkg.has_file("header.json"));
	CHECK(pkg.has_file("filesystem.json"));
	CHECK(pkg.has_file(pkg.get_header().luabin));
	CHECK(pkg.get_header().is_app());

	// Run it: the app writes its result to the global `result`.
	PackageSet set;
	CHECK(set.open_app(out) == OK);
	LuaRuntime rt;
	rt.init();
	rt.set_file_reader(PackageSet::reader, &set);
	checks++;
	if (pkg.get_header().runtime == "fizzle") {
		std::vector<String> none;
		err = fizzle_load(rt, fizzle_find_compiler()) && fizzle_setup_for_package(rt, pkg.get_header().root_url, none) ? fizzle_run(rt, pkg.get_header().luabin) : FAILED;
	} else {
		err = rt.do_file(pkg.get_header().luabin);
	}
	if (err != OK) {
		failures++;
		printf("FAILED running project %s\n", p_name.c_str());
	} else {
		CHECK_EQ(rt.get_global("result"), "ok");
		printf("ok   project %s -> %s\n", p_name.c_str(), out.c_str());
	}
	rt.close();
}

int main(int argc, char **argv) {
	String tests = argc > 1 ? str_replace(argv[1], "\\", "/") : String("tests");
	register_core_types();
	register_lua_script_types();
	ClassDB::register_class<TestNode>();
	ClassDB::register_class<TestRes>();
	ClassDB::register_class<Counter>();

	String tmp = fs_absolute(tests + "/../build/test-output");
	fs_make_dir(tmp);

	test_variant();
	test_containers();
	test_object();
	test_json();
	test_zip_and_msgpack(tmp);
	printf("ok   C++ tests\n");
	run_lua_tests(tests + "/lua");
	CHECK_EQ(TestRes::live, 0); // NativeReferences released when Lua collects them.
	test_project(tests + "/projects", "hello_lua", tmp, false);
	test_project(tests + "/projects", "hello_fizzle", tmp, true);

	CHECK_EQ(TestNode::live, 0);
	unregister_core_types();
	printf("\n%d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}
