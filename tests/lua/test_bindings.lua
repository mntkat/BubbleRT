-- Exercises the libsunaba-style bindings. Fails with error() on the first wrong value.
local function eq(a, b, what)
	if a ~= b then error((what or "value") .. ": expected " .. tostring(b) .. ", got " .. tostring(a), 2) end
end

-- Variant
local v = Variant.new(5)
eq(v:getType(), 2, "INT type")
eq(Variant.getTypeName(v:getType()), "int")
eq(v:asInt(), 5)
eq(Variant.fromFloat64(2.5):asFloat(), 2.5)
eq(Variant.fromString("hi"):asString(), "hi")
eq(Variant.new(nil):isNull(), true)
eq(Variant.new(3):eq(Variant.new(3)), true)

-- ArrayList: 0-based, values come back as Variants
local a = ArrayList.new({ 3, 1, 2 })
eq(a:size(), 3)
a:sort()
eq(a:get(0):asInt(), 1)
eq(a[2]:asInt(), 3)
a[0] = 10
eq(a:get(0):asInt(), 10)
a:append("x")
eq(#a, 4)
eq(a:has("x"), true)
local t = a:toTable()
eq(t[1], 10)
eq(t[4], "x")

-- Dictionary
local d = Dictionary.new()
d:set("a", 1)
d:set("b", ArrayList.new({ 1, 2 }))
eq(d:size(), 2)
eq(d:get("a"):asInt(), 1)
eq(d:has("b"), true)

-- Math types
local p = Vector2.new(1, 2) + Vector2.new(3, 4)
eq(p.x, 4)
eq(p.y, 6)
eq((p * 2).x, 8)
eq(Color.html("#ff0000").r, 1)
-- An unboxed Variant is the value itself, in Lua and for fizzle.
do
	local d = Dictionary.new()
	d:set("v", Vector2.new(5, 6))
	d:set("c", Color.new(0, 1, 0))
	eq(d:get("v"):asAny().y, 6)
	eq(bubblert.toFizzle(d:get("v")).x, 5)
	eq(bubblert.toFizzle(d:get("c")).g, 1)
end

-- NativeObject: a C++ class registered by the test program
local n = NativeObject.new("TestNode")
eq(n:getClass(), "TestNode")
eq(n:isClass("Object"), true)
eq(n:get("health"):asInt(), 100)
n:set("health", 40)
eq(n:call("get_health", ArrayList.new()):asInt(), 40)
eq(n:call("add", ArrayList.new({ 2, 3 })):asInt(), 5)
eq(n:call("add", ArrayList.new({ 2 })):asInt(), 12)
eq(n:call("greet", { "lua" }):asString(), "hello lua")
eq(n:hasMethod("hurt"), true)
eq(NativeObject.callStatic("TestNode", "twice", { 4 }):asInt(), 8)

-- Signals into Lua functions
local got
n:connect("died", function(overkill) got = overkill end)
n:call("hurt", { 45 })
eq(got, 5, "signal argument")

-- Callable
local c = Callable.new(function(x, y) return x * y end)
eq(c:call(ArrayList.new({ 6, 7 })):asInt(), 42)
eq(c(6, 7), 42, "__call gives plain values")
local bound = Callable.new(n, "add"):bind(ArrayList.new({ 1 }))
eq(bound:call({ 2 }):asInt(), 3)

n:free()
eq(n:isNull(), true)

-- NativeReference: refcounted, freed when Lua drops it
local r = NativeReference.new("TestRes")
r:set("value", "kept")
eq(r:get("value"):asString(), "kept")
r = nil
collectgarbage()

