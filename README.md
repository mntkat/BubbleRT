# FizzleRT

A runtime for [fizzle](../fizzle) apps that runs on older versions of Windows. It is built with
Visual C++ 2008 (C++03), uses Lua 5.1, and only needs KERNEL32.dll (subsystem 5.00, so Windows
2000 and later). SDL 1.2 is in the tree but not wired in yet.

It has five parts:

- **`FizzleRT/core`**: a Godot-style Variant and Object system: Variant (Godot 4 type numbers),
  Array, Dictionary, StringName, Vector2/Vector2i/Rect2/Rect2i/Color, Object, RefCounted
  and `Ref<T>`, ClassDB with method binds, properties, signals and constants, Callable and
  Signal, ObjectDB, MessageQueue (deferred calls), Engine singletons and JSON.
- **`FizzleRT/script`**: Lua 5.1 bindings in libsunaba's style: the globals `Variant`,
  `ArrayList`, `Dictionary`, `NativeObject`, `NativeReference`, `Callable`, `Signal`,
  `Vector2`, `Vector2i`, `Rect2`, `Rect2i` and `Color`, with camelCase methods, so Sunaba's
  Haxe externs and fizzle foreign classes line up. `LuaRuntime` owns a state.
- **`FizzleRT/io`**: Sunaba's IoInterface system (see below). Apps reach their files
  through URL roots such as `app://` and `user://`.
- **`FizzleRT/project`**: a gamepak-style build system. A `.fzproj` file is packed into an
  `.fzx` (app) or `.fzl` (library), and those packages are run.
- **`FizzleRT/main.cpp`**: the `FizzleRT` command line.

## Building

```powershell
.\build.bat test
```

`build.bat` finds Visual Studio 2008 itself, compiles Lua as C++ (`/TP`, so a Lua error
unwinds C++ destructors), and writes `build\FizzleRT.exe` and `build\fizzlert_tests.exe`.
It also copies the fizzle compiler (`..\fizzle\bin\fizzle.lua`) next to the exe and builds the
core library (`lib\fizzlert`) into `build\libraries\fizzlert.fzl`. `build.bat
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
build. Imports from other URL roots are read from libraries: the installed ones (below) and
the project's `"libraries"` entries, each a `.fzl` path relative to the project or a library
name looked up as `<libraries folder>\<name>.fzl`. It then writes an uncompressed zip with the assets (paths relative to the assets
folder). Sunaba's JSON resource formats (`.vscn`, `.vpfb`, ...) are converted to MessagePack
with `.dat` added to the name, as gamepak does. The zip also gets `header.json` (`name`,
`version`, `rootUrl`, `luabin`, `runtime`, `type`) and `filesystem.json`. As in gamepak, a
`lua` project's runtime is written as `sunaba-lua`.

When an app runs, FizzleRT sets it up the way Sunaba's App does:

- The package is mounted with an `IoInterfaceZip` at its `rootUrl` (for example `app://`).
  Each `--lib` package is mounted at its own `rootUrl`, then every installed library
  (`*.fzl` in the `libraries` folder next to `FizzleRT.exe`, or in `%FIZZLERT_LIBRARIES%`)
  whose `rootUrl` is not taken yet.
- A `FileSystemIo` serves `user://`, the app's data folder:
  `%APPDATA%\FizzleRT\appdata\<name>\`, or `%FIZZLERT_USER_DIR%\appdata\<name>\`.
- These are registered with an `IoManager`, which scripts get as the global `__ioManager`.
  The globals `__appName`, `__appType` and `_LUAPATH` or `_FZPATH` are set too.
- `require`, `loadfile`, `dofile`, `fizzlert.readfile` and the fizzle compiler all read
  through the IoManager. Relative paths are inside the app.
- The main file runs as `rootUrl + luabin`, for example `app://Main.fz`. Fizzle `#import`s
  of URLs such as `mylib://Util.fz` are read through the IoManager too.

The fizzle compiler is looked for in `%FIZZLERT_FIZZLE%`, then as `fizzle.lua` or
`lib\fizzle.lua` next to `FizzleRT.exe`.

## IoInterface

The `FizzleRT/io` classes port Sunaba's `IoInterface`, `SystemIoBase`, `FileSystemIo`,
`VirtualIo`, `IoInterfaceZip` and `IoManager`. They are registered in ClassDB under
Sunaba's names, with Sunaba's PascalCase methods:

- `PathUrl`, `GetFilePath`
- `LoadText`, `SaveText`, `LoadBytes`, `SaveBytes`
- `GetFileList(path, extension, recursive)`, `GetFileListAll`
- `FileExists`, `DeleteFile`, `MoveFile`
- `CreateDirectory`, `DeleteDirectory`, `DirectoryExists`
- `GetTempFilename`, `Request`
- IoManager also has `Register`, `Unregister`, `RegisterPath`, `GetPathUrls`,
  `IsVirtualPath`, `GetIoInterface`, `GetFileUrl` and `GetFullPath`.

They behave as Sunaba's do:

- Reads try each registered interface in turn.
- Writes go to the interface whose `PathUrl` starts the path.
- Packages are read-only.
- A missing file reads as nil.

```lua
local function call(method, ...) return __ioManager:call(method, ArrayList.new({ ... })) end
call("SaveText", "user://save.txt", "hello")
print(call("LoadText", "user://save.txt"):asString())
for i, f in ipairs(call("GetFileList", "app://", ".png", true):asArrayList():toTable()) do print(f) end

local io = NativeReference.new("FileSystemIo")      -- serve another folder
io:call("Open", ArrayList.new({ "C:/saves/", "saves://" }))
__ioManager:call("Register", ArrayList.new({ io }))
```

Some things differ from Sunaba:

- Bytes are binary strings (Lua strings), because FizzleRT has no `ByteArray`/
  `PackedByteArray` Variant yet.
- `RemoteIo` and `IoInterfaceExtension` are not ported.
- libsunaba's Haxe `sunaba.io` classes are not supported. They create their native objects
  through GDScript factories and call them through the C# `TryCallResult`, and FizzleRT has
  neither. Lua and fizzle code calls `__ioManager` directly.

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

From fizzle, use the core library below.

## The core library (fizzlert)

`lib\fizzlert` is FizzleRT's core library, as libsunaba's `sunaba.core` and `sunaba.io`
are Sunaba's. It is written in fizzle, built by `build.bat` into
`build\libraries\fizzlert.fzl` and mounted for every app and build at `fizzlert://`:

```
#import "fizzlert://FizzleRT.fz"

using FizzleRT;          // App
using FizzleRT.Core;     // BaseObject, Reference, Json, Convert, VariantType, ErrorCode
using FizzleRT.IO;       // IoInterface, IoManager, FileSystemIo, IoInterfaceZip

class Hero extends BaseObject {
	constructor() { super("Player"); }
	get health() : Int { return get("health"); }
	func hurt(amount : Int) : Void { call("hurt", [amount]); }
}

func onDied() { print("died"); }

var hero := new Hero();
hero.connect("died", onDied);
App.io.saveData("user://save.json", { "best" : hero.health });
```

Engine objects are fizzle classes that take and return fizzle values (`Array`, `Dictionary`,
other `BaseObject`s):

- `Core/Object.fz`:
  - `BaseObject(?source)` creates an engine object of a class (`"Player"`) or wraps an
    existing one. It is not reference counted, so `free()` it when you are done.
  - `Reference(?source)` is for `RefCounted` classes.
  - Both offer `call`, `callv`, `get`, `set`, `className`, `isClass`, the meta methods,
    `hasMethod`, `hasSignal`, `getMethodList`, `connect(signal, function)`, `emitSignal`,
    `isNull` and `native` (the engine object).
  - `Json.parse`, `Json.stringify` and `Json.getError` use the native `Json` class.
  - `Convert` turns fizzle values into engine values and back.
- `Core/Types.fz`: `VariantType` (Godot 4 numbering) and `ErrorCode` constants.
- `IO/IoInterface.fz`: libsunaba's IO API in camelCase over the engine's IoInterface classes:
  - `loadText` (null when missing), `saveText`, `loadBytes`, `saveBytes`.
  - `loadData` and `saveData` (JSON).
  - `getFileList` and `getFileListAll` (`Array<String>`), `fileExists`, `deleteFile`,
    `moveFile`, and the directory methods.
  - `pathUrl`, `request`.
  - `IoManager` adds `register`, `registerPath`, `getPathUrls` and `getIoInterface`.
- `App.fz`: `App.io` (the app's IoManager), `App.name`, `App.type`, `App.args`.
- `Core/Native.fz`: the raw Lua bindings (`Variant`, `ArrayList`, `NativeDictionary`, `Callable`,
  `Signal`, `Vector2`, `Rect2`, `Color`, `NativeObject`, ...) as foreign classes. They come from
  `require("fizzlert.<Global>")`, and the runtime registers those modules. The engine's
  `Dictionary` is called `NativeDictionary` here, because fizzle has its own.

`tests/projects/hello_fizzle` uses the library.

## Tests

`tests/test_main.cpp` covers the core, the packaging code and the IoInterface classes. It also runs
`tests/lua/*.lua` against the bindings, then builds and runs the sample projects in
`tests/projects`: a Lua app, which uses `__ioManager` with a library (`hello_lib.fzl`) and
`user://`, and a fizzle app on the core library.

## Not done yet

- SDL 1.2: no window, input or audio yet. The bundled `SDL-1.2-main` is not built.
- Packages do not record the libraries they need: `"libraries"` is used at build time only,
  and running an app mounts the installed and `--lib` libraries.
- Script classes (`NativeObject.new` with a script type other than 0) and Sunaba's other API
  classes (nodes, resources and so on) are not implemented.
