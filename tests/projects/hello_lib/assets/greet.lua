-- A library module, read by apps through __ioManager at hellolib://greet.lua.
return function(name) return "hello " .. name .. " from hello_lib" end
