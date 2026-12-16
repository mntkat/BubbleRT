-- An app that brings its own native extension (ext/sample.fzext, with ext/bin/sample_pkg.dll).
local loaded = NativeObject.callStatic("NativeExtensionManager", "get_loaded_extensions", {}):asArrayList()
assert(loaded:has("app://ext/sample.fzext"), "the package's extension is loaded")

local c = NativeReference.new("PkgSampleCounter")
c:call("add", { 4 })
assert(c:get("value"):asInt() == 4)
assert(c:call("greet", { "app" }):asString() == "Hello, app from PkgSampleCounter")
assert(NativeObject.getService("PkgSampleService"):get("value"):asInt() == 7)
result = "ok"
