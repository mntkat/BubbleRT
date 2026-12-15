# FizzleRT

A runtime for [fizzle](../fizzle) apps that runs on older versions of Windows. It is built with
Visual C++ 2008 (C++03), uses Lua 5.1, and only needs KERNEL32.dll (subsystem 5.00, so Windows
2000 and later). SDL 1.2 is in the tree but not wired in yet.

It has four parts:

- **`FizzleRT/core`**: a Godot-style Variant and Object system: Variant (Godot 4 type numbers),
  Array, Dictionary, StringName, Vector2/Vector2i/Rect2/Rect2i/Color, Object, RefCounted
  and `Ref<T>`, ClassDB with method binds, properties, signals and constants, Callable and
  Signal, ObjectDB, MessageQueue (deferred calls), Engine singletons and JSON.
- **`FizzleRT/script`**: Lua 5.1 bindings in libsunaba's style: the globals `Variant`,
  `ArrayList`, `Dictionary`, `NativeObject`, `NativeReference`, `Callable`, `Signal`,
  `Vector2`, `Vector2i`, `Rect2`, `Rect2i` and `Color`, with camelCase methods, so Sunaba's
  Haxe externs and fizzle foreign classes line up. `LuaRuntime` owns a state.
- **`FizzleRT/project`**: a gamepak-style build system. A `.fzproj` file is packed into an
  `.fzx` (app) or `.fzl` (library), and those packages are run.
- **`FizzleRT/main.cpp`**: the `FizzleRT` command line.

## Building

```powershell
.\build.bat test
```

`build.bat` finds Visual Studio 2008 itself, compiles Lua as C++ (`/TP`, so a Lua error
unwinds C++ destructors), and writes `build\FizzleRT.exe` and `build\fizzlert_tests.exe`.
It also copies the fizzle compiler (`..\fizzle\bin\fizzle.lua`) next to the exe. `build.bat
debug` makes a debug build. You can also open `FizzleRT.sln` in Visual Studio 2008 and build
it there: the project is a console app with the same sources and settings.

`tools\gen_method_bind.py` generates `core\method_bind.gen.h`, the method binds for 0 to 6
arguments. Run it again if you change how many arguments are supported.

## Projects and packages

A `.fzproj` has the same fields as gamepak's `.sproj`:

```json
{
	"name": "hello",
	"version": "1.0.0",
	"rootUrl": "app://",
	"type": "executable",
	"language": "fizzle",
	"assetsdir": "assets",
	"luabin": "Main.fz"
}
```

- `type`: `executable` or `minigame` build an `.fzx`; `library` or `plugin` build an `.fzl`.
- `language`: `fizzle` (the default) or `lua`. Haxe projects are not supported.
- `luabin`: the main file, relative to the assets folder.
- `compilerFlags`: `"--no-check"` skips the fizzle type check.

```powershell
FizzleRT build hello.fzproj            # writes bin\hello.fzx
FizzleRT build hello.fzproj -o out.fzx
FizzleRT info bin\hello.fzx
FizzleRT bin\hello.fzx [args...]
FizzleRT run bin\hello.fzx --lib mylib.fzl -- args...
FizzleRT script.fz | script.lua        # run a loose file
```

A build type checks fizzle projects with `fizzle.lua`, starting from the main file and
following its imports, with `rootUrl` mapped to the assets folder; type errors stop the
build. It then writes an uncompressed zip with the assets (paths relative to the assets
folder). Sunaba's JSON resource formats (`.vscn`, `.vpfb`, ...) are converted to MessagePack
with `.dat` added to the name, as gamepak does. The zip also gets `header.json` (`name`,
`version`, `rootUrl`, `luabin`, `runtime`, `type`) and `filesystem.json`. As in gamepak, a
`lua` project's runtime is written as `sunaba-lua`.

When an app runs, `require`, `loadfile`, `dofile` and `fizzlert.readfile` read from inside
the package. For `fizzle` apps the compiler reads through the package too: `rootUrl` stands
for the package root, `require("Name")` also finds `Name.fz`, and the main file is compiled
when the app starts. A library's files are reached through its own `rootUrl`.

The fizzle compiler is looked for in `%FIZZLERT_FIZZLE%`, then as `fizzle.lua` or
`lib\fizzle.lua` next to `FizzleRT.exe`.

## Engine classes from Lua and fizzle

A C++ class registered with `ClassDB` can be used from scripts by name:

```cpp
class Player : public Object {
	FZCLASS(Player, Object)
	int health;
protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_health", "health"), &Player::set_health);
		ClassDB::bind_method(D_METHOD("get_health"), &Player::get_health);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "health"), "set_health", "get_health");
		ADD_SIGNAL(MethodInfo("died"));
	}
	...
};
ClassDB::register_class<Player>();
```

```lua
local p = NativeObject.new("Player")
p:set("health", 10)
print(p:call("get_health", ArrayList.new()):asInt())
p:connect("died", function() print("died") end)
```

From fizzle, declare the globals as `foreign class`es (see
`tests/projects/hello_fizzle/assets/Native.fz`).

## Tests

`tests/test_main.cpp` covers the core and the packaging code. It also runs
`tests/lua/*.lua` against the bindings, then builds and runs the sample projects in
`tests/projects` (a Lua app and a fizzle app).

## Not done yet

- SDL 1.2: no window, input or audio yet. The bundled `SDL-1.2-main` is not built.
- Libraries are not used at build time: the type check does not see the `.fzl` files a
  project uses.
- Script classes (`NativeObject.new` with a script type other than 0) and Sunaba's other API
  classes (nodes, resources and so on) are not implemented.
