# BubbleRT

A runtime for [fizzle](../fizzle) apps that runs on older versions of Windows. It is built with
Visual C++ 2008 (C++03), uses Lua 5.1, and only needs KERNEL32.dll (subsystem 5.00, so Windows
2000 and later). An optional native extension provides SDL 1.2 video, input and audio.

It has six parts:

- **`BubbleRT/core`**: a Godot-style Variant and Object system: Variant (Godot 4 type numbers),
  Array, Dictionary, StringName, Vector2/Vector2i/Rect2/Rect2i/Color, Object, RefCounted
  and `Ref<T>`, ClassDB with method binds, properties, signals and constants, Callable and
  Signal, ObjectDB, MessageQueue (deferred calls), Engine singletons and JSON.
- **`BubbleRT/script`**: Lua 5.1 bindings in libsunaba's style: the globals `Variant`,
  `ArrayList`, `Dictionary`, `NativeObject`, `NativeReference`, `Callable`, `Signal`,
  `Vector2`, `Vector2i`, `Rect2`, `Rect2i` and `Color`, with camelCase methods, so Sunaba's
  Haxe externs and fizzle foreign classes line up. `LuaRuntime` owns a state.
- **`BubbleRT/io`**: Sunaba's IoInterface system (see below). Apps reach their files
  through URL roots such as `app://` and `user://`.
- **`BubbleRT/extension`**: native extensions in the manner of Godot's GDExtension: DLLs,
  written in C against `bubblert_extension.h`, that add classes to the engine (see below).
- **`BubbleRT/project`**: a gamepak-style build system. A `.fzproj` file is packed into an
  `.fzx` (app) or `.fzl` (library), and those packages are run.
- **`BubbleRT/main.cpp`**: the `BubbleRT` command line.

## Building

```powershell
.\build.bat test
```

`build.bat` finds Visual Studio 2008 itself, compiles Lua as C++ (`/TP`, so a Lua error
unwinds C++ destructors), and writes `build\BubbleRT.exe` and `build\bubblert_tests.exe`.
It also builds the sample native extension (`tests\extensions\sample`) into
`build\test_extensions` for the tests, copies the fizzle compiler (`..\fizzle\bin\fizzle.lua`) next to the exe and builds the
core library (`lib\bubblert`) into `build\libraries\bubblert.fzl`. It builds the bundled
SDL 1.2 sources with the Windows SDK and installs the extension in `build\extensions\sdl12`. `build.bat
debug` makes a debug build. You can also open `BubbleRT.sln` in Visual Studio 2008 and build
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
BubbleRT build hello.fzproj            # writes bin\hello.fzx
BubbleRT build hello.fzproj -o out.fzx
BubbleRT info bin\hello.fzx
BubbleRT bin\hello.fzx [args...]
BubbleRT run bin\hello.fzx --lib mylib.fzl -- args...
BubbleRT script.fz | script.lua        # run a loose file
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

When an app runs, BubbleRT sets it up the way Sunaba's App does:

- The package is mounted with an `IoInterfaceZip` at its `rootUrl` (for example `app://`).
  Each `--lib` package is mounted at its own `rootUrl`, then every installed library
  (`*.fzl` in the `libraries` folder next to `BubbleRT.exe`, or in `%BUBBLERT_LIBRARIES%`)
  whose `rootUrl` is not taken yet.
- A `FileSystemIo` serves `user://`, the app's data folder:
  `%APPDATA%\BubbleRT\appdata\<name>\`, or `%BUBBLERT_USER_DIR%\appdata\<name>\`.
- These are registered with an `IoManager`, which scripts get as the global `__ioManager`.
  The globals `__appName`, `__appType` and `_LUAPATH` or `_FZPATH` are set too.
- `require`, `loadfile`, `dofile`, `bubblert.readfile` and the fizzle compiler all read
  through the IoManager. Relative paths are inside the app.
- The main file runs as `rootUrl + luabin`, for example `app://Main.fz`. Fizzle `#import`s
  of URLs such as `mylib://Util.fz` are read through the IoManager too.

The fizzle compiler is looked for in `%BUBBLERT_FIZZLE%`, then as `fizzle.lua` or
`lib\fizzle.lua` next to `BubbleRT.exe`.

## IoInterface

The `BubbleRT/io` classes port Sunaba's `IoInterface`, `SystemIoBase`, `FileSystemIo`,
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

- Bytes are binary strings (Lua strings), because BubbleRT has no `ByteArray`/
  `PackedByteArray` Variant yet.
- `RemoteIo` and `IoInterfaceExtension` are not ported.
- libsunaba's Haxe `sunaba.io` classes are not supported. They create their native objects
  through GDScript factories and call them through the C# `TryCallResult`, and BubbleRT has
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

**The interface** is `BubbleRT/extension/bubblert_extension.h`, a plain C (C89) header, so an
extension can be built with any compiler, including the Visual C++ 2008 that builds BubbleRT.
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

- **Installed:** every `.fzext` in the `extensions` folder next to `BubbleRT.exe`, or in
  `%BUBBLERT_EXTENSIONS%`, including subfolders. They are loaded at startup, before any
  initialization level runs.
- **The command line:** `BubbleRT --ext my.fzext run app.fzx`. The `--ext` options come before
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

## SDL 1.2 extension

The extension registers the static class `SDL12`. Video starts when a script opens a
window. This Lua script draws a rectangle and exits when the window closes or Escape is pressed.
Save it as `window.lua` and run `.\build\BubbleRT.exe window.lua`.

```lua
local function sdl(method, ...)
    return NativeObject.callStatic("SDL12", method, { ... }):asAny()
end

assert(sdl("open_window", 640, 480, "BubbleRT"), sdl("get_error"))
local running = true
while running do
    local event = sdl("poll_event")
    while event do
        if event.type == "quit" or (event.type == "key_down" and event.key == "escape") then
            running = false
        end
        event = sdl("poll_event")
    end
    sdl("clear", 0x182030)
    sdl("fill_rect", 20, 20, 80, 60, 0xff8040)
    sdl("present")
    sdl("delay", 16)
end
sdl("close_window")
```

- `open_window(width, height, title)` sets a 32-bit software video mode. Calling it again
  changes the mode of SDL's single window. `set_title(title)` renames the open window.
  `clear(rgb)` and `fill_rect(x, y, width, height, rgb)` accept colors as `0xRRGGBB`.
  `blend_rect(x, y, width, height, rgb, alpha)` mixes the color into what is already there,
  from `0` (unchanged) to `1` (opaque). `get_pixel(x, y)` reads back a color, or returns -1
  outside the surface. Call `present()` to display the result.
- `create_image(width, height)` makes a black off-screen `SDL12Sprite`. After
  `draw_to(sprite)`, the calls `clear`, `fill_rect`, `blend_rect`, `draw_sprite` and
  `get_pixel` work on that image instead of the window, until `draw_to_screen()`. Any sprite can
  be a target, and images work without a window. `sprite_width(sprite)` and
  `sprite_height(sprite)` give its size. `save_bmp(sprite)` returns the bytes of a BMP file,
  which `load_bmp` reads back. SDL 1.2 has no PNG support.
- `load_bmp(bytes, transparentRgb = -1)` decodes an uncompressed Windows RGB BMP
  into a reference-counted `SDL12Sprite`. Pass a binary string from the app's assets.
  Omit the color key for an opaque sprite, or pass an RGB color to make that color
  transparent. On failure the method returns nil and sets `get_error()`.
- `draw_sprite(sprite, x, y)` draws the sprite at its original size, with its top-left
  corner at `(x, y)`. Parts outside the window are clipped. The decoded sprite can be
  reused after closing and reopening a window. Its last reference releases the surface.
- `get_ticks()` returns the milliseconds since an arbitrary start. Subtract two readings
  to time a frame.
- `poll_event()` returns nil when the queue is empty. Each event has a `type`. Keyboard
  events (`key_down`, `key_up`) include the SDL key name, symbol and modifier mask in
  `key`, `sym` and `mod`. Mouse events carry `x` and `y`, plus `dx` and `dy` for
  `mouse_motion` or `button` for `mouse_down` and `mouse_up`. Window events include
  `quit` and `expose`. Other events carry their numeric SDL type in `code`.
- Audio goes through a 16-channel mixer on one playback device. The device opens at 44.1 kHz
  16-bit stereo on the first sound, or with `open_audio()`, which returns false without one.
  It stays open until `stop_audio()`. The extension accepts mono or stereo PCM WAV at 8 or
  16 bits and 8000–192000 Hz, and resamples it to the device format.
  - `load_sound(bytes)` decodes WAV bytes once into a reference-counted `SDL12Sound`, or
    returns nil. Pass a binary string, for example
    `__ioManager:call("LoadBytes", { "app://sound.wav" }):asString()` in a packaged app.
    `sound_length(sound)` is its length in seconds.
  - `play_sound(sound, volume = 1, loop = false)` mixes it in on a free channel and returns
    the channel number, or -1 when all 16 channels are busy.
  - `is_playing(channel)` and `stop_channel(channel)` check and stop one channel.
    `stop_sounds()` stops them all. `set_volume(volume)` and `get_volume()` control the
    master volume from 0 to 1.
  - A channel keeps its sound alive until the sound ends or the channel stops.
  - `play_wav(bytes)` plays one clip without keeping an `SDL12Sound`. Each call replaces
    the clip that the previous call started.
  - `stop_audio()` stops everything and releases the device.
- Window setup, drawing, presentation, playback and `delay(milliseconds)` return a
  boolean. Read `get_error()` immediately after a failure. Unloading the extension closes
  its window and audio device.

To distribute it as an installed extension, copy `build\extensions\sdl12` into the
runtime's `extensions` directory. To bundle it with one app, copy that folder into the
app's assets and use a runtime without a second installed copy. The descriptor lists
`bin/SDL.dll` as a dependency so the package loader extracts it alongside the binding.

The bundled SDL 1.2 has one local change, in `src/audio/windib/SDL_dibaudio.c`.
`DIB_WaitDone` now treats a buffer that was never queued as finished. Before, closing the
audio device right after opening it could wait forever.

### Fizzle sample apps

Import `bubblert://BubbleRT.fz` and use the `BubbleRT` namespace to call the typed
`SDL12` wrapper. For example, `SDL12.openWindow(480, 270, "Harbor")` opens a window,
and `SDL12.playWav(App.io.loadBytes("app://C5.wav"))` plays a packaged clip.
`SDL12.pollEvent()` returns an `SDL12Event`, or `null` when the queue is empty.
Read `event.type` to select the relevant fields, such as `event.key` for a key press
or `event.x`, `event.y` and `event.button` for a mouse click. When an SDL operation
reports failure, the wrapper throws with the method name and SDL's error message.

Night Crossing loads the ferry before entering its frame loop. Each frame draws the
harbor, then the sprite, then calls `SDL12.present()`.

```fizzle
var ferry := SDL12.loadBmp(App.io.loadBytes("app://ferry.bmp"), 0xff00ff);
// Draw at the current position inside the frame loop.
SDL12.drawSprite(ferry, x, y);
```

| Sample | What to try |
| --- | --- |
| [Night Crossing](samples/night_crossing/assets/Main.fz) | Watch the ferry cross the harbor. Press **Space** to pause or resume the animation. |
| [Pocket Chime](samples/pocket_chime/assets/Main.fz) | Click a bar or press **A**, **S** or **D** to play C, E or G. Each strike lights the bar and plays a PCM WAV loaded from the app package. |
| [Bounce](samples/bounce/assets/Main.fz) | Click to add a ball. **Space** pauses, **Backspace** removes every ball. |
| [Paint](samples/paint/assets/Main.fz) | Paint with the left mouse button and erase with the right. **1**–**6** pick a color, **[** and **]** resize the brush, **C** clears and **S** saves to `user://painting.bmp`, which is reloaded at the next start. |
| [Synth](samples/synth/assets/Main.fz) | Press **A** to **K** to play a C major scale made in code as square-wave WAVs. Notes overlap. **Z** and **X** change the octave, and **Space** starts or stops a looping chord. |

Bounce, Paint and Synth are ports of FizzleRT's SDL3 examples. Bounce draws see-through
shadows and times its frames with `getTicks`. Paint draws on an off-screen image. Synth mixes
notes on separate channels. The one difference from FizzleRT is that Paint saves a BMP file
instead of a PNG.

From the repository root, run `.\build.bat` once to build BubbleRT, the Fizzle core library
and the SDL extension. Then build and run a sample by name. For example:

```powershell
.\build\BubbleRT.exe build samples\night_crossing\night_crossing.fzproj
.\build\BubbleRT.exe run samples\night_crossing\bin\night_crossing.fzx
```

Replace `night_crossing` with `pocket_chime`, `bounce`, `paint` or `synth` to run another sample.
Press **Esc** or close the window to exit. For a hands-off preview, append `-- --demo`
to the run command. Night Crossing exits after one crossing, Pocket Chime plays all three
notes, Bounce drops in eight balls, Paint draws a wave in each color without saving, and
Synth plays the scale followed by about two seconds of the chord.

## The core library (bubblert)

`lib\bubblert` is BubbleRT's core library, as libsunaba's `sunaba.core` and `sunaba.io`
are Sunaba's. It is written in fizzle, built by `build.bat` into
`build\libraries\bubblert.fzl` and mounted for every app and build at `bubblert://`:

```
#import "bubblert://BubbleRT.fz"

using BubbleRT;          // App
using BubbleRT.Core;     // BaseObject, Reference, Json, Convert, VariantType, ErrorCode
using BubbleRT.IO;       // IoInterface, IoManager, FileSystemIo, IoInterfaceZip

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
  `require("bubblert.<Global>")`, and the runtime registers those modules. The engine's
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

`build.bat test` also runs `tests/extensions/sdl12.lua` with SDL's dummy video and audio
drivers to exercise the installed extension without opening a window or a sound device.

## Not done yet

- Packages do not record the libraries they need: `"libraries"` is used at build time only,
  and running an app mounts the installed and `--lib` libraries.
- Script classes (`NativeObject.new` with a script type other than 0) and Sunaba's other API
  classes (nodes, resources and so on) are not implemented.
