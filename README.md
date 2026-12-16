# FizzleRT

A runtime for [fizzle](../fizzle) apps that runs on older versions of Windows. It is built with
Visual C++ 2008 (C++03), uses Lua 5.1, and only needs KERNEL32.dll (subsystem 5.00, so Windows
2000 and later). SDL 1.2 is in the tree but not wired in yet.

It has six parts:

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
- **`FizzleRT/extension`**: native extensions in the manner of Godot's GDExtension: DLLs,
  written in C against `fizzlert_extension.h`, that add classes to the engine (see below).
- **`FizzleRT/project`**: a gamepak-style build system. A `.fzproj` file is packed into an
  `.fzx` (app) or `.fzl` (library), and those packages are run.
- **`FizzleRT/main.cpp`**: the `FizzleRT` command line.

## Building

```powershell
.\build.bat test
```

`build.bat` finds Visual Studio 2008 itself, compiles Lua as C++ (`/TP`, so a Lua error
unwinds C++ destructors), and writes `build\FizzleRT.exe` and `build\fizzlert_tests.exe`.
It also builds the sample native extension (`tests\extensions\sample`) into
`build\test_extensions` for the tests, copies the fizzle compiler (`..\fizzle\bin\fizzle.lua`) next to the exe and builds the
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

## Native extensions

A native extension is a DLL that adds classes to the engine at run time, in the manner of
Godot's GDExtension. Its classes are used exactly like built-in ones: from Lua with
`NativeObject.new` / `NativeReference.new`, from fizzle through the core library, and from
C++ through `ClassDB`.

**The interface** is `FizzleRT/extension/fizzlert_extension.h`, a plain C (C89) header, so an
extension can be built with any compiler, including the Visual C++ 2008 that builds FizzleRT.
Nothing crosses it but pointers, integers and doubles: engine values (Variants) and objects
are opaque pointers, and strings are UTF-8, copied into buffers the extension provides.

- **The entry symbol** is given `get_proc_address`, which finds the engine's functions by
  name. Each one has a typedef named after it: `"variant_set_int"` is an
  `FZInterfaceVariantSetInt`. The entry symbol then fills in an `FZInitialization` with
  `initialize` and `deinitialize` callbacks.
- **Initialization levels:** `FZ_INITIALIZATION_CORE` runs once the core classes exist (register
  your classes here). `FZ_INITIALIZATION_SCRIPT` runs once the Lua and IO classes exist too.
  At shutdown they run in reverse order.
- **What an extension can do:**
  - Register classes (`classdb_register_class`) whose parent is an engine class such as
    `Object` or `RefCounted`. The engine creates the parent object and asks the extension for
    its instance data (`create_instance_func`), then frees that data when the object goes
    (`free_instance_func`). Notifications and `to_string` are optional callbacks.
  - Register on those classes: methods (with argument types, default values, `STATIC`,
    `CONST` and `VARARG` flags), properties, signals and integer constants.
  - Use Variants, arrays and dictionaries; call, get, set and emit signals on any object;
    instantiate engine classes; and register engine singletons (`NativeObject.getService`).

```c
static void m_add(void *ud, FZClassInstancePtr self, const FZConstVariantPtr *args, FZInt argc,
		FZVariantPtr r_return, FZCallError *r_error) {
	Counter *c = (Counter *)self;
	c->value += variant_as_int(args[0]);
	variant_set_int(r_return, c->value);
}
...
classdb_register_class(library, "SampleCounter", "RefCounted", &info);
m = method("add", m_add, 1, amount_names, int_type, 1, FZ_VARIANT_TYPE_INT);
classdb_register_method(library, "SampleCounter", &m);
```

`tests/extensions/sample/sample.c` is a complete extension that uses all of this.

**A `.fzext` file** describes an extension. It uses INI syntax, like Godot's `.gdextension`:

```ini
[configuration]
entry_symbol = "sample_extension_init"
compatibility_minimum = "1.0"

[libraries]
windows.x86_32 = "bin/sample.dll"        ; relative to the .fzext ("res://" means the same)
windows.debug = "bin/sample_debug.dll"

[dependencies]
windows = ["bin/helper.dll"]             ; more DLLs to copy out of a package with it
```

A `[libraries]` key is a set of dot-separated tags: `windows`, `x86_32` (`x86_64` in a 64-bit
build), and `debug` or `release`. The entry whose tags all apply and are most in number wins.

**Where extensions are loaded from:**

- **Installed:** every `.fzext` in the `extensions` folder next to `FizzleRT.exe`, or in
  `%FIZZLERT_EXTENSIONS%`, including subfolders. They are loaded at startup, before any
  initialization level runs.
- **The command line:** `FizzleRT --ext my.fzext run app.fzx`. The `--ext` options come before
  the command, and there may be several.
- **Packages:** an app or library package (`.fzx`/`.fzl`) can contain `.fzext` files and their
  DLLs. DLLs can only be loaded from disk, so they are first copied to a temporary folder,
  together with their `[dependencies]`, so the library finds them there. Such an extension
  runs the levels already reached at once, and it is unloaded, and its folder deleted, when
  the app finishes.

**Unloading:** at shutdown, or when an app's extension is unloaded, the engine runs the
deinitialization levels, then unregisters any classes the extension left registered. An
object of an extension class that is still alive then loses its extension data: it becomes a
plain object of its engine class, and a warning is printed. Scripts can list the loaded
extensions (`NativeExtensionManager.get_loaded_extensions()`, `get_extension(path)`, which
returns a `NativeExtension` with `get_class_list()` and so on). Scripts cannot load native code
themselves.

**Limits:**

- An extension class must extend an engine class, not another extension class.
- Only Windows is supported. A class name can only be registered once, so two extensions (or
  two copies of one) cannot both register the same class.
- An extension class's objects are made by name (`ClassDB::instantiate`, as scripts do). In
  C++, `memnew(RefCounted)` always makes a plain `RefCounted`.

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

The native extension tests load the sample extension as an installed one
(`build\test_extensions`). They use its classes from C++ (`ClassDB`) and from Lua
(`tests/lua/test_extension.lua`). They also run `tests/projects/hello_ext`, an app package that
carries its own build of the sample, and check unloading and objects that outlive their
extension. Without the DLLs, these tests are skipped.

## Not done yet

- SDL 1.2: no window, input or audio yet. The bundled `SDL-1.2-main` is not built.
- Packages do not record the libraries they need: `"libraries"` is used at build time only,
  and running an app mounts the installed and `--lib` libraries.
- Script classes (`NativeObject.new` with a script type other than 0) and Sunaba's other API
  classes (nodes, resources and so on) are not implemented.
