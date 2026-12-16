-- The sample native extension (tests/extensions/sample), seen from Lua like any engine class.
-- The test program loads it as an installed extension; without it (no DLL built) this is skipped.
local function eq(a, b, what)
	if a ~= b then error((what or "value") .. ": expected " .. tostring(b) .. ", got " .. tostring(a), 2) end
end
local loaded = NativeObject.callStatic("NativeExtensionManager", "get_loaded_extensions", {}):asArrayList()
if loaded:size() == 0 then
	print("skip: the sample extension is not loaded")
	return
end

local c = NativeReference.new("SampleCounter")
eq(c:getClass(), "SampleCounter")
eq(c:isClass("RefCounted"), true)
eq(c:call("add", {}):asInt(), 1, "default argument")
eq(c:call("add", { 5 }):asInt(), 6)
eq(c:get("value"):asInt(), 6, "property")
c:set("value", 40)
eq(c:call("get_value", {}):asInt(), 40)
eq(c:call("greet", { "lua" }):asString(), "Hello, lua from SampleCounter")
eq(NativeObject.callStatic("SampleCounter", "twice", { 21 }):asInt(), 42, "static method")
eq(c:call("sum", { 1, 2, 3.5 }):asFloat(), 6.5, "vararg method")
local list = c:call("make_list", { 3 }):asArrayList()
eq(list:size(), 3)
eq(list:get(2):asInt(), 2)
local d = c:call("to_dictionary", {}):asDictionary()
eq(d:get("class"):asString(), "SampleCounter")
eq(c:call("count_keys", { d }):asInt(), 2)

-- its signal, into a Lua function
local seen
c:connect("changed", function(value) seen = value end)
c:call("add", { 2 })
eq(seen, 42, "signal")

-- objects passed in and out: another counter, read through its instance and called
local other = NativeReference.new("SampleCounter")
other:set("value", 8)
eq(c:call("absorb", { other }):asInt(), 50)
eq(c:call("call_on", { other, "add", 2 }):asInt(), 10)
eq(other:get("value"):asInt(), 10)

-- its singleton
local service = NativeObject.getService("SampleService")
eq(service:getClass(), "SampleCounter")
eq(service:get("value"):asInt(), 7)

-- the extension's classes, as the manager reports them
local ext = NativeObject.callStatic("NativeExtensionManager", "get_extension", { loaded:get(0):asString() }):asReference()
local classes = ext:call("get_class_list", {}):asArrayList()
eq(classes:has("SampleCounter"), true)
eq(classes:has("SampleTally"), true)

local t = NativeObject.new("SampleTally")
t:call("bump", {})
eq(t:call("bump", {}):asInt(), 2)
t:free()
