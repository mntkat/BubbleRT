# BubbleRT

A runtime for [fizzle](../fizzle) apps that runs on older versions of Windows, on modern macOS, in web browsers and
on the Nintendo 3DS.
On Windows it is built with Visual C++ 2008 (C++03) and only needs KERNEL32.dll (subsystem 5.00, so
Windows 2000 and later). On macOS it runs natively, from macOS 11, and there is a build for
[Mac OS X 10.6 Snow Leopard](#mac-os-x-106-snow-leopard). In a browser it is
WebAssembly (see [In a web page](#in-a-web-page)). On the 3DS it is homebrew (see [On a Nintendo 3DS](#on-a-nintendo-3ds)).
It uses Lua 5.1. Optional native
extensions provide SDL 1.2 video, input and audio, a 2D/3D renderer over Direct3D 9 (Windows),
Metal (macOS), citro3d (3DS), OpenGL 2.0, OpenGL ES 2.0 and OpenGL 1.1, and 3D physics by Box3D.

It has seven parts:

- **`BubbleRT/core`**: a Godot-style Variant and Object system: Variant (Godot 4 type numbers),
  Array, Dictionary, StringName, Vector2/Vector2i/Rect2/Rect2i/Color, Object, RefCounted
  and `Ref<T>`, ClassDB with method binds, properties, signals and constants, Callable and
  Signal, ObjectDB, MessageQueue (deferred calls), Engine singletons, JSON, and Node and SceneTree.
- **`BubbleRT/script`**: Lua 5.1 bindings in libsunaba's style: the globals `Variant`,
  `ArrayList`, `Dictionary`, `NativeObject`, `NativeReference`, `Callable`, `Signal`,
  `Vector2`, `Vector2i`, `Rect2`, `Rect2i` and `Color`, with camelCase methods, so Sunaba's
  Haxe externs and fizzle foreign classes line up. `LuaRuntime` owns a state. It also has
  Lua 5.2's `bit32`, which the fizzle compiler needs.
- **`BubbleRT/io`**: Sunaba's IoInterface system (see below). Apps reach their files
  through URL roots such as `app://` and `user://`.
- **`BubbleRT/extension`**: native extensions in the manner of Godot's GDExtension: DLLs
  (`.dylib` files on macOS), written in C against `bubblert_extension.h`, that add classes to the engine (see below).
- **`BubbleRT/scene`**: a Godot-style user interface: controls, containers, themes, windows and BXML
  markup (see [User interface](#user-interface)).
- **`BubbleRT/project`**: a gamepak-style build system. A `.fzproj` file is packed into an
  `.fzx` (app) or `.fzl` (library), and those packages are run.
- **`BubbleRT/main.cpp`**: the `BubbleRT` command line.

## Building

### Windows

```powershell
.\build.bat test
```

`build.bat` finds Visual Studio 2008 itself, compiles Lua as C++ (`/TP`, so a Lua error
unwinds C++ destructors), and writes `build\BubbleRT.exe` and `build\bubblert_tests.exe`.
It also builds the sample native extension (`tests\extensions\sample`) into
`build\test_extensions` for the tests, copies the fizzle compiler (`..\fizzle\bin\fizzle.lua`) next to the exe when it is newer, and builds the
core library (`lib\bubblert`) into `build\libraries\bubblert.fzl`. It builds the bundled
SDL 1.2 sources with the Windows SDK and installs the extension in `build\extensions\sdl12`, and
builds the renderer extension into `build\extensions\renderer` and the [Box3D](#physics) one into `build\extensions\box3d`. `build.bat
debug` makes a debug build. You can also open `BubbleRT.sln` in Visual Studio 2008 and build
it there: the project is a console app with the same sources and settings.

### macOS

```bash
./build.sh test
```

`build.sh` does the same with the clang of Xcode or the Command Line Tools
(`xcode-select --install`), and writes `build/BubbleRT` and `build/bubblert_tests`. Only what
changed is compiled again. `./build.sh debug` makes a debug build. It builds for this Mac's
processor; for a universal build, name both:

```bash
ARCHS="arm64 x86_64" ./build.sh
```

`MACOSX_DEPLOYMENT_TARGET` is the oldest macOS to run on, 11.0 by default.

### Mac OS X 10.6 Snow Leopard

```bash
MACOSX_DEPLOYMENT_TARGET=10.6 ARCHS=x86_64 ./build.sh test
```

This is made on a modern Mac, with today's Xcode (tested with 27.3), as the compilers of that time do not know the
Objective-C that the extensions are written in. It goes to `build/macos-10.6`, and runs on Macs with a 64-bit
Intel processor (Core 2 or later), from 10.6.0; tests on an Apple silicon Mac need Rosetta. What 10.6 lacks is in
`extensions/macos/old`, and is linked in: the ARC runtime, some functions of C, Core Text and AppKit, and
libc++ over the system's libstdc++. After a change, `check_symbols.sh` there compares a build with copies of
an old Mac's libraries.

To test on the old Mac, copy `build/macos-10.6`, `tests`, `lib` and `README.md` there, in the same places, and run
`tests/run_macos.sh build/macos-10.6`.

Two things are left out: Metal, so the Renderer uses `gl20`, or `gl11` with graphics that have no OpenGL 2.0,
such as Intel's GMA 950; and the browser plugin, whose sandbox needs a later macOS.

### WebAssembly

```powershell
python build_web.py --emsdk C:\emsdk test
```

`build_web.py` needs [Emscripten](https://emscripten.org) (tested with 7.0.5), from `--emsdk`, `%EMSDK%` or the
`PATH`, and runs on any system. It writes a web site with the samples to `build/web`. `test` also runs the tests
that need no browser, `debug` makes a debug build, and `serve` shows the site at `http://localhost:8080`.
See [In a web page](#in-a-web-page).

### Nintendo 3DS

```powershell
python build_3ds.py
```

`build_3ds.py` needs [devkitPro](https://devkitpro.org) with its `3ds-dev` packages (tested with devkitARM's GCC 16.1), from
`--devkitpro`, `%DEVKITPRO%` or its usual folder, and a BubbleRT for this system (`build.bat` or `build.sh`), which packs the
samples. It writes `build/3ds/BubbleRT.3dsx`, for the Homebrew Launcher or an emulator. `debug` makes a debug build, `test` also
makes the tests, and `app` makes a `.3dsx` of one app, or a `.cia` if `-o` names one:

```powershell
python build_3ds.py app build\3ds\samples\orbit.fzx -o orbit.3dsx --title Orbit --author Me
```

It also writes `build/3ds/BubbleRT.cia`, to install on a console with custom firmware, if it finds two tools that devkitPro does
not have: [makerom](https://github.com/3DSGuy/Project_CTR/releases) (tested with 0.19.0) and
[bannertool](https://github.com/carstene1ns/3ds-bannertool/releases) (tested with 1.2.3). Put their programs in `build/tools` or on
the `PATH`. `extensions/3ds/bubblert.rsf` lists what the installed app may use, such as the system's services.
The HOME Menu plays 2.9 seconds of `3ds-splash.wav` for the selected app, as it allows no more than 3: `make_banner_sound` in
`build_3ds.py` picks them.

See [On a Nintendo 3DS](#on-a-nintendo-3ds).

The rest of this file has Windows commands and paths. On macOS, `.\build\BubbleRT.exe` is
`./build/BubbleRT`, paths have `/`, and an environment variable written `%NAME%` is `$NAME`.

### Generated code

`tools\gen_method_bind.py` generates `core\method_bind.gen.h`, the method binds for 0 to 7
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
	"scriptdir": "src",
	"assetsdir": "assets",
	"luabin": "Main.fz"
}
```

- `type`: `executable` or `minigame` build an `.fzx`; `library` or `plugin` build an `.fzl`.
- `language`: `fizzle` (the default) or `lua`. Haxe projects are not supported.
- `scriptdir`: the source folder (optional). Its scripts (`.fz` files, or `.lua` files in a `lua`
  project) are packed at the root of the package next to the assets, so `src\lib\Util.fz` is
  `app://lib/Util.fz`. Other files in it are not packed. A script replaces an asset of the same
  path. Without `scriptdir`, the scripts are in the assets folder.
- `assetsdir`: the assets folder (`assets` by default). All of its files are packed.
- `luabin`: the main file, relative to `scriptdir`, or to the assets folder without one.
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
following its imports, with `rootUrl` mapped to the source folder (`scriptdir`, or the assets
folder without one); type errors stop the build. Imports from other URL roots are read from libraries: the installed ones (below) and
the project's `"libraries"` entries, each a `.fzl` path relative to the project or a library
name looked up as `<libraries folder>\<name>.fzl`. It then writes an uncompressed zip with the assets and
scripts (paths relative to their folders). Sunaba's JSON resource formats (`.vscn`, `.vpfb`, ...) are converted to MessagePack
with `.dat` added to the name, as gamepak does. The zip also gets `header.json` (`name`,
`version`, `rootUrl`, `luabin`, `runtime`, `type`) and `filesystem.json`. As in gamepak, a
`lua` project's runtime is written as `sunaba-lua`.

When an app runs, BubbleRT sets it up the way Sunaba's App does:

- The package is mounted with an `IoInterfaceZip` at its `rootUrl` (for example `app://`).
  Each `--lib` package is mounted at its own `rootUrl`, then every installed library
  (`*.fzl` in the `libraries` folder next to `BubbleRT.exe`, or in `%BUBBLERT_LIBRARIES%`)
  whose `rootUrl` is not taken yet.
- A `FileSystemIo` serves `user://`, the app's data folder:
  `%APPDATA%\BubbleRT\appdata\<name>\` (on macOS,
  `~/Library/Application Support/BubbleRT/appdata/<name>/`), or
  `%BUBBLERT_USER_DIR%\appdata\<name>\`.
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

A native extension is a DLL (a `.dylib` on macOS) that adds classes to the engine at run time, in the manner of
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
macos = "bin/libsample.dylib"

[dependencies]
windows = ["bin/helper.dll"]             ; more DLLs to copy out of a package with it
```

A `[libraries]` key is a set of dot-separated tags: `windows` or `macos`; `x86_32`, `x86_64`
or `arm64`; and `debug` or `release`. The entry whose tags all apply and are most in number wins.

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
  the app finishes. On macOS, a library finds the ones next to it through `@loader_path`.

**Unloading:** at shutdown, or when an app's extension is unloaded, the engine runs the
deinitialization levels, then unregisters any classes the extension left registered. An
object of an extension class that is still alive then loses its extension data: it becomes a
plain object of its engine class, and a warning is printed. Scripts can list the loaded
extensions (`NativeExtensionManager.get_loaded_extensions()`, `get_extension(path)`, which
returns a `NativeExtension` with `get_class_list()` and so on). Scripts cannot load native code
themselves.

**Limits:**

- An extension class must extend an engine class, not another extension class.
- On the web there are no libraries to load. An extension is linked into BubbleRT instead: its `.fzext` has
  `web = "static/<name>"`, and `extensions/web/static_extensions.cpp` gives the entry symbol of that name to
  `NativeExtensionManager::add_static_extension`. Packages that carry their own native code do not run there.
- A class name can only be registered once, so two extensions (or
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
`bin/SDL.dll` (`bin/libSDL.dylib`) as a dependency so the package loader extracts it alongside the binding.

The bundled SDL 1.2 has one local change, in `src/audio/windib/SDL_dibaudio.c`.
`DIB_WaitDone` now treats a buffer that was never queued as finished. Before, closing the
audio device right after opening it could wait forever.

SDL 1.2's own Mac drivers use parts of macOS that no longer exist, so the extension has others:
`extensions/sdl12/sdl_cocoa.m` for the window and input, and `sdl_coreaudio.c` for sound. A window
has one pixel per point, enlarged on a Retina display. **Command** is SDL's `meta` key, and
Control-click is a right click.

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

## Renderer extension

`extensions\renderer` registers the static class `Renderer`, plus `RendererTexture` and
`RendererMesh`. The extension draws 2D and 3D graphics in a Win32 or Cocoa window it owns, a
web page's canvas or the screens of a 3DS, through one of these backends:

| Backend | API | Notes |
| --- | --- | --- |
| `d3d9` | Direct3D 9, fixed function | Windows only. `d3d9.dll` is loaded when a window opens, so the extension still loads without DirectX 9. |
| `metal` | Metal | macOS only, and not in a build for Mac OS X 10.6. |
| `gl20` | OpenGL 2.0, GLSL 1.10 | Uses vertex buffer objects. |
| `gles2` | OpenGL ES 2.0, GLSL ES 1.00 | Uses ANGLE (`libEGL.dll` and `libGLESv2.dll` next to the extension's DLL or on the DLL search path), or else, on Windows, the driver's WGL ES2 profile. On macOS, ANGLE is `libEGL.dylib` and `libGLESv2.dylib`. In a web page it is WebGL, and the only backend. Shares its renderer with `gl20`. |
| `citro3d` | PICA200, through citro3d | Nintendo 3DS only, and the only backend there. Textures are at most 1024x1024. |
| `gl11` | OpenGL 1.1, fixed function | Every Windows has it, at worst as Microsoft's software renderer. macOS still has OpenGL 2.1, which Apple deprecated. |

`open_window(width, height, title, backend = "auto", flags = 0)` takes a backend name or a
comma-separated list to try in order. `"auto"` tries `d3d9,gl20,gl11` on
Windows, `metal,gl20,gl11` on macOS `gles2` in a web page and `citro3d` on the 3DS, or the list in `%BUBBLERT_RENDERER%`. A backend that only
another system has is passed over. Flags are added together: `FLAG_HIDDEN` (1), `FLAG_VSYNC` (2) and
`FLAG_RESIZABLE` (4). `get_backend()`, `get_backends()` and `get_info()` (`vendor`, `renderer`,
`version`, `max_texture_size`, `npot`) describe the device.

```lua
local function r(method, ...) return NativeObject.callStatic("Renderer", method, { ... }):asAny() end
assert(r("open_window", 640, 400, "Cube"), r("get_error"))
local cube = r("mesh_cube", 1, 0x40a0ff)
local running = true
while running do
    local event = r("poll_event")
    while event do
        if event.type == "quit" or (event.type == "key_down" and event.key == "escape") then running = false end
        event = r("poll_event")
    end
    r("begin_3d", 60, 0.1, 100)
    r("look_at", 2, 2, 3, 0, 0, 0)
    r("clear", 0x101828)
    r("rotate", r("get_ticks") / 20, 0, 1, 0)
    r("draw_mesh", cube)
    r("begin_2d")
    r("fill_rect", 10, 10, 100, 8, 0xffffff, 0.5)
    r("present")
end
r("close_window")
```

- **Modes.** `begin_2d()` is the default. It draws in pixels from the top-left corner, with no
  depth test and no lighting. `begin_3d(fov = 60, near = 0.1, far = 1000)` gives a perspective
  camera with depth testing, aimed with
  `look_at(eye_x, eye_y, eye_z, target_x, target_y, target_z, up = 0, 1, 0)`, and
  `begin_3d_ortho(height, near = 0.1, far = 1000)` one without perspective. All reset the
  transform.
- **Transforms.** `push_transform`, `pop_transform` (32 levels), `identity`,
  `translate(x, y, z = 0)`, `rotate(degrees, x = 0, y = 0, z = 1)`,
  `scale(x, y, z = 1)` and `multiply_transform` (12 numbers: the X, Y and Z axes and the origin) apply to everything drawn after them, in both modes.
- **Drawing.**
  - `clear(rgb)` clears color and depth; `clear_depth()` clears depth only.
  - `fill_rect`, `fill_triangle`, `draw_line` and `draw_line_3d` take an `0xRRGGBB` color and
    an alpha from 0 to 1.
  - `draw_texture(texture, x, y, width = -1, height = -1, rgb, alpha)` and
    `draw_texture_region(texture, sx, sy, sw, sh, x, y, width, height, rgb, alpha)` draw
    textures. The color tints them.
  - `draw_mesh(mesh, texture = nil, rgb, alpha)` draws a mesh, optionally textured and tinted.
- **State.** `set_blend_mode` (`BLEND_NONE`, `BLEND_ALPHA`, `BLEND_ADD`, `BLEND_MULTIPLY`),
  `set_cull_mode` (`CULL_NONE`, `CULL_BACK`, `CULL_FRONT`; front faces are counter-clockwise)
  and `set_depth_test(test, write = test)`.
- **Lighting.** In 3D, meshes are lit per vertex by one directional light,
  `set_light(dx, dy, dz, rgb)`, plus `set_ambient(rgb)`. `set_lighting(false)` turns it off.
- **Meshes.** `mesh_cube`, `mesh_plane`, `mesh_sphere`, or
  `create_mesh(vertices, indices = nil, lines = false)`. A custom mesh takes 9 numbers per
  vertex (`x, y, z, nx, ny, nz, u, v, rgb`) and at most 65536 vertices.
- **Textures.** `load_bmp(bytes, transparent_rgb = -1, smooth = false)` reads 1- to 32-bit
  uncompressed BMPs. `create_texture(width, height, rgba = "", smooth = false)` and
  `update_texture(texture, rgba)` take RGBA bytes, top row first. Backends that need
  power-of-two textures (`gl11`, `gles2`, some Direct3D 9 cards) get resized copies.
- **Resource lifetime.** Textures and meshes keep their data in the engine, so they can be made
  before a window opens. They survive closing the window and switching backends, and are
  uploaded again the next time they are drawn.
- **Events.** `poll_event()` returns the same events as SDL12 (`quit`, `key_down`/`key_up` with
  SDL-style key names, `mouse_motion`, `mouse_down`/`mouse_up`). It also returns `text`,
  `mouse_wheel`, `mouse_leave`, `resize`, `expose`, `focus_gained` and `focus_lost`. `wait_events(ms)`
  sleeps until there is one. Each has the id of its `window`.
- **More windows.** `create_window(width, height, title, flags = FLAG_RESIZABLE, owner = 0)` opens
  another window on the same device and returns its id. Windows share textures and meshes. Drawing,
  `present`, `get_pixel`, `get_width`, `set_title`, `set_cursor`, `resize_window`, `move_window`,
  `center_window`, `show_window` and `enable_window` are about the one picked with
  `select_window(id)`, which starts it as `begin_2d` does. `get_window()` is its id. Closing one of
  these gives a `window_close` event rather than `quit`; `destroy_window(id)` closes it, and
  `close_window` closes them all. The flags `FLAG_POPUP` (no frame, never active) and
  `FLAG_PASS_THROUGH` (the mouse goes through) are for menus and tooltips, `shape_window(rgb)` cuts the
  pixels of a color out of a window, and `get_screen_rect(x, y)` is the screen at a point. Only the main window waits for vsync.
- **Readback and timing.** `get_pixel(x, y)` reads the frame drawn so far, before `present()`.
  `read_pixels(x, y, width, height)` reads a rectangle as RGB bytes, for screenshots.
  `get_ticks`, `delay` and `get_error` work as in SDL12.
- **Text.** `load_font(source, size, weight = 0, italic = false)` takes the name of an installed font
  or the bytes of a TrueType or OpenType file. `draw_text(font, text, x, y, rgb, alpha)` draws UTF-8
  text with its baseline at `y`; `text_width`, `char_advance`, `font_ascent` and `font_descent`
  measure it. Characters the font lacks come from other installed fonts.
- **Desktop.** `set_clipboard`, `get_clipboard`, `set_cursor(shape)` and `is_dark_mode()`.

On macOS, sizes and positions are in points. On a Retina display, shapes and text are drawn at its
full resolution, and `get_pixel` gives the average of a point's pixels. **Command** counts as
**Ctrl** in events, so the usual shortcuts (**Command-C** and so on) work. Control-click is a right
click, and **Command-Q** sends the main window's `quit` event.

From fizzle, `bubblert://BubbleRT.fz` wraps the extension as `Renderer`, `RendererTexture`,
`RendererMesh`, `RendererFont` and `RendererEvent`, with camelCase methods (`Renderer.openWindow`,
`Renderer.drawMesh`, ...). Failed calls throw. The [Orbit](samples/orbit/assets/Main.fz) sample
shows a lit, textured 3D scene with a 2D overlay. Press **1**–**4** to switch backends while it
runs:

```powershell
.\build\BubbleRT.exe build samples\orbit\orbit.fzproj
.\build\BubbleRT.exe run samples\orbit\bin\orbit.fzx -- --backend gl11
```

## Browser plugin

`plugins/npapi` is an NPAPI plugin for Windows and macOS that runs `.fzx` apps in web pages. `build.bat`
and `build.sh` build it into `build/npapi` if they find the
[NPAPI SDK](https://github.com/projg2/npapi-sdk): in `NPAPI_SDK`, or a `npapi-sdk` folder next to BubbleRT
or in your home folder. It comes with a copy of the runtime, the core library and the SDL and Renderer
extensions.

- **Windows**: `npBubbleRT.dll` is for 32-bit browsers and `npBubbleRT64.dll` for 64-bit ones. To install
  it, make a `plugins` folder in the browser profile and copy the DLL and the `BubbleRT` folder there. The
  64-bit one is only built if there is a newer Visual Studio with C++ too. Apps in a page need Windows 8
  or later.
- **macOS**: copy `BubbleRT.plugin` to `~/Library/Internet Plug-Ins`, or to a `plugins` folder in the
  browser profile.

```html
<embed type="application/x-bubblert" src="orbit.fzx" args="--backend gl20" width="640" height="400">
```

- An app whose main window is resizable gets the element's size, and `resize` events. Any other is
  scaled to fit. `args` are the app's arguments, separated by spaces.
- Scripts can read the element's `state` (`empty`, `loading`, `running`, `ended` or `failed`), `error`,
  `exitCode` and `version`, and call `stop()`, `start()` and `start(url)`.
- `Renderer.isEmbedded()` tells an app that it is in a page. It then has one window: `createWindow`
  fails, a second `Window` does not open, and popups and tooltips are drawn inside the main one.

**Apps in a page are not trusted.** Each runs in its own process (`BubbleRT --embed`), in a sandbox: on
macOS one that it enters before it reads the package, on Windows an AppContainer that the plugin starts it
in. It has no network, cannot start programs, and cannot read or write the user's files. `user://` is a
folder for the site the app came from, in `~/Library/Application Support/BubbleRT/web` or
`%LOCALAPPDATA%\BubbleRT\web`. Windows also keeps a folder for each site's container in
`%LOCALAPPDATA%\Packages`, named `bubblert.web.` and a number. The plugin lets app containers read its
`BubbleRT` folder. Packages with native extensions are refused. An app
gets the clipboard's text only when the user presses the keys to paste, and can only copy
just after a click or key press. The process ends when the page or the browser goes.

On Windows the plugin was tested in the 32-bit and 64-bit Pale Moon 35.1.1.

**Pale Moon for Apple silicon** (seen in 35.1.1) refuses every NPAPI plugin, this one included. Its check
of a plugin's processor type knows only Intel and PowerPC
(`GetArchitecturesForBinary` has no case for `CPU_TYPE_ARM64`), so plugins are listed as `[INVALID]` in the
profile's `pluginreg.dat`. The plugin was tested in a copy of that version with the check corrected.

## In a web page

The plugin above has to be installed. Without it, BubbleRT also runs in any browser with WebAssembly, as a program
([how to build it](#webassembly)). `build/web` is all static files, for any web server: `index.html` runs an app
that is picked, dropped or named in the address (`?app=samples/orbit.fzx&arg=--demo`), and `player.js` puts apps
in pages of your own:

```js
import { play } from './player.js';
const app = await play({ container: document.querySelector('#app'), app: 'orbit.fzx', args: [], onPrint: console.log });
const exitCode = await app.ended; // or app.quit() to close it
```

The same `.fzx` files run as on other systems. Keep `runtime/` next to `player.js`; the server should send `.wasm`
as `application/wasm`, and compress it.

- **Three builds.** Scripts have loops that wait, and WebAssembly has to be paused for that. `player.js` picks the
  best build that the browser can run; `build: 'basic'`, or `?build=basic` for `index.html`, forces one.
  - `jspi` lets the browser pause it (JavaScript Promise Integration). It is the smallest and fastest.
  - `asyncify` does that itself, for browsers that only have WebAssembly's exceptions.
  - `basic` only uses the first version of WebAssembly and its sign extension, for
    [Pale Moon](https://www.palemoon.org): the tests and all the samples were run in its 32-bit and 64-bit 35.1.1 for
    Windows. An app has at most 512 MB of memory there, and 2 GB in the others.
- **A script that never waits** (`pollEvent`, `present`, `delay` and `waitEvents` all do) freezes the page.
- **Windows.** An app has one, a canvas, and `Renderer.isEmbedded()` is true. As in the plugin, `createWindow` fails,
  a second `Window` does not open, dialogs included, and popups and tooltips are drawn inside the main one. A
  resizable window fills its container, whatever size it asks for.
- **Files.** `user://` is kept in the browser's storage (IndexedDB). Each app name has a folder there,
  but apps on one site are not protected from each other. An app
  has no network and does not see the user's files.
- **Sound** starts at the user's first click or key press, as browsers require.
- **Input.** The clipboard's text is only there once the user has pressed Ctrl+V. The browser keeps a few keys, such as
  Ctrl+T, Ctrl+W and F5. There is no on-screen keyboard on phones, and no input methods for Chinese or Japanese.

`extensions/web` has what the extensions share there: the canvas, its events and the clipboard.

## On a Nintendo 3DS

`BubbleRT.3dsx` ([how to build it](#nintendo-3ds)) goes in the SD card's `3ds` folder. It lists the samples and the `.fzx` files in
`sdmc:/3ds/BubbleRT/apps`. Libraries that apps need go in `libraries` next to that folder, `user://` is in `appdata`, and what the
last app printed is in `log.txt`.

`BubbleRT.cia` is the same as an app of the HOME Menu, and uses the same folder. Install it with a title manager such as FBI. That needs
custom firmware that skips signature checks, such as Luma3DS, as only Nintendo can sign one. A `.cia` replaces an installed one of the same app:
`build_3ds.py app` tells apps apart by the name in their package.

- **Screens.** An app has one window, as in a web page, and `Renderer.isEmbedded()` is true. Both screens show all of it: the upper
  one is easier to see, and the lower one can be touched. It is scaled to fit. A resizable window is at most 480x288, so
  that its text can be read; a layout that needs more is cut off at the edges, as the UI gallery is. Other windows have the size
  that they ask for, drawn with at most 1024x512 pixels. There is no stereoscopic 3D.
- **Input.** The touch screen is the mouse, and its right button while L is held. The other keys are:

  | 3DS | App |
  | --- | --- |
  | +Control Pad, Circle Pad | Arrow keys |
  | A, B, X, Y | Enter, Escape, Space, Tab |
  | R with up or down, C Stick | Mouse wheel |
  | ZL, ZR | Page Up, Page Down |
  | SELECT | The system's keyboard, to type text |
  | START | Closes the window (a `quit` event) |

- **Compiling.** The fizzle compiler is slow there: half a minute or more for an app with a user interface or a scene. So `build_3ds.py` compiles the samples, and the app of
  `build_3ds.py app`, beforehand. An app from the SD card is compiled when it first starts, and what the compiler made is
  kept in `compiled` until the app or a library changes.
- **Memory.** An app and the compiler have about 47 MB on an Old 3DS, which was enough to compile the scene sample, and more on a
  New 3DS. A large app may need `build_3ds.py app`, as that does not compile on the device.
- **Speed.** Physics is slow: a tick of 40 touching bodies takes about 60 ms in an emulator, 20 times what a PC needs.
- **Sound** needs the console's DSP firmware in `sdmc:/3ds/dspfirm.cdc`, which homebrew such as DSP1 puts there. Without it,
  apps run silently.
- **Extensions** are linked in: `renderer`, `sdl12` and `box3d`. An app that carries another cannot run.

It was tested in the Azahar emulator, as a New 3DS and partly as an Old 3DS, and not yet on a console.

`extensions/3ds` has what the extensions share there (screens, input and time) and the launcher.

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
  - `loadData` and `saveData` (JSON; `loadData` also finds the files that a build packed as MessagePack).
  - `getFileList` and `getFileListAll` (`Array<String>`), `fileExists`, `deleteFile`,
    `moveFile`, and the directory methods.
  - `pathUrl`, `request`.
  - `IoManager` adds `register`, `registerPath`, `getPathUrls` and `getIoInterface`.
- `Core/Math3D.fz`: `Vector3`, `Basis`, `Transform3D` and `Transform2D`, after Godot's.
- `Renderer.fz`: the renderer extension (see above). `SDL12.fz`: the SDL 1.2 extension.
- `App.fz`: `App.io` (the app's IoManager), `App.name`, `App.type`, `App.args`.
- `Core/Native.fz`: the raw Lua bindings (`Variant`, `ArrayList`, `NativeDictionary`, `Callable`,
  `Signal`, `Vector2`, `Rect2`, `Color`, `NativeObject`, ...) as foreign classes. They come from
  `require("bubblert.<Global>")`, and the runtime registers those modules. The engine's
  `Dictionary` is called `NativeDictionary` here, because fizzle has its own.

`tests/projects/hello_fizzle` uses the library.

## User interface

A UI framework after Godot 4's, with libsunaba's names and markup: a tree of nodes, controls that
lay themselves out with anchors or in containers, themes, and BXML files for screens. The
Renderer extension draws it, so it runs on Direct3D 9, Metal and every OpenGL backend.

```
#import "bubblert://UI.fz"

using BubbleRT.Core;
using BubbleRT.UI;

class Counter extends Widget {
	private var count : Int;

	func init() : Void {
		load("app://Counter.bxml");
		count = 0;
		var label : Label = find("count");
		var button : Button = find("add");
		button.onPressed(() => {
			count++;
			label.text = "You clicked me " + count + " times!";
		});
	}
}

var tree := new SceneTree();
tree.root.title = "Counter";
tree.root.size = new Vector2i(400, 300);
tree.root.addChild(new Counter());
tree.run();
```

```xml
<bxml fullscreen="true" name="counter">
	<body>
		<CenterContainer fullRect="true">
			<VBoxContainer separation="8">
				<Label name="count" text="You clicked me 0 times!"/>
				<Button name="add" text="Click me!"/>
			</VBoxContainer>
		</CenterContainer>
	</body>
</bxml>
```

The [UI gallery](samples/ui_gallery/assets/Main.fz) sample shows the controls and themes:

```powershell
.\build\BubbleRT.exe build samples\ui_gallery\ui_gallery.fzproj
```

```powershell
.\build\BubbleRT.exe run samples\ui_gallery\bin\ui_gallery.fzx -- --theme "Dark Red"
```

### Nodes and windows

`Node` (in `BubbleRT/core`) has a name, a parent and children: `add_child`, `get_node("Box/Ok")`,
`find_child("Ok")`, groups, `queue_free()` and the signals `ready`, `tree_entered` and so on.
Nodes are not reference counted: freeing one frees its children, and a node that never got a
parent must be freed by hand.

`SceneTree` runs a tree. `run()` goes on until `quit()`; `process(delta)` runs one frame, for apps
with their own loop. Its `root` is the `Window`. The window opens at the first frame, is drawn
again only when something changed, and quits the tree when closed (unless `auto_accept_quit` is
off; `close_requested` is emitted either way). Popups, menus
and tooltips can go past the edge of their window, up to the edge of the screen. With `headless` on it never opens, but layout and `push_input(event)` work, which is how
the tests click buttons. To draw a game under the UI, turn on `transparent_bg` and draw with
`Renderer` in the `draw_background` signal.

A `Window` anywhere below the root is another window of the desktop, for a tool or a dialog. It is
open while it is `visible`, and what is in it is laid out in it, with its own focus and popups. It
takes the theme of what it is in.

```
var about := new Window();
about.title = "About";
about.size = new Vector2i(300, 150);
about.exclusive = true;
about.addChild(new AboutBox());
tree.root.addChild(about);
```

- `show()`, `hide()` and `popupCentered(size)`. The close button emits `close_requested` and hides the
  window, unless `auto_accept_quit` is off.
- `position` is on the screen. Without one, the window opens over the window it is in.
- `transient` keeps it above the window it is in, and closes it with that one. `exclusive` also stops
  that window's input until this one is hidden, as a dialog does.
- `size` and `position` can be changed while it is open; `resizable` and `transient` count when it opens.
- `hidden` is for tests: the window is open but never shown. To take a window away, use `visible`.

Closing the root's window ends the tree, and closes the others. A window is drawn again only when
something in it changes. In BXML, write `<Window title="About" size="300, 150" visible="false">` with its
controls in it.

Popups and tooltips have a small OS window each, which never takes the focus and moves along with the
window. To the controls they are still in their window: positions, `gui_input` and `push_input` are in
its coordinates, which may be outside of it. `getPopupArea()` is the room there is. `embed_popups`
draws them inside the window instead, for screenshots, for example.

### Controls

| | |
|---|---|
| Containers | `HBoxContainer`, `VBoxContainer`, `GridContainer`, `MarginContainer`, `CenterContainer`, `PanelContainer`, `HFlowContainer`, `VFlowContainer`, `HSplitContainer`, `VSplitContainer`, `ScrollContainer`, `TabContainer`, `DockContainer` (see [Tool windows](#tool-windows)) |
| Buttons | `Button`, `CheckBox` (a radio button in a `ButtonGroup`), `CheckButton`, `OptionButton`, `MenuButton` |
| Text | `Label`, `LineEdit`, `TextEdit`, `CodeEdit` (see [Code editor](#code-editor)) |
| Numbers | `HSlider`, `VSlider`, `SpinBox`, `ProgressBar`, `HScrollBar`, `VScrollBar` |
| Other | `Panel`, `ColorRect`, `TextureRect` (PNG), `ItemList`, `TabBar`, `HSeparator`, `VSeparator`, `Popup`, `PopupPanel`, `PopupMenu`, `Widget` |

Properties, methods, signals and numbers are Godot's: `size_flags_horizontal`, `grab_focus()`,
`text_submitted`. Tab, the arrow keys, Enter and Space work as in Godot. In fizzle they are in
camelCase, and each signal has a method that connects it: `button.onPressed(...)`,
`edit.onTextSubmitted(...)`. From Lua, use `NativeObject.new("Button")` with `get`, `set`, `call`
and `connect`. For a control of your own, connect to a `Control`'s `draw` signal (and call its
`draw_rect`, `draw_string`, ... there) and to `gui_input`.

`lib/bubblert/assets/UI/Classes.fz` is generated from the engine's classes: after changing what
one binds, build, run `python tools\gen_ui_library.py` and build again.

### Tool windows

A `DockContainer` has `ToolWindow`s around a center, as classic IntelliJ does. Every edge with tool windows has
a stripe of buttons that show and hide them. Whatever else is in the container is the center.

```xml
<DockContainer name="dock" fullRect="true" leftSize="220" bottomSize="160">
	<TabContainer name="editors"/>
	<ToolWindow name="project" title="Project" shortcut="1"><ItemList/></ToolWindow>
	<ToolWindow name="structure" title="Structure" split="true"><ItemList/></ToolWindow>
	<ToolWindow name="run" title="Run" dockSide="bottom" visible="false"><TextEdit/></ToolWindow>
</DockContainer>
```

- A tool window is open while it is `visible`. `activate()` also gives it the focus.
- `dockSide` is `left`, `top`, `right` or `bottom`. Each side has two places, the second for those with `split` on,
  and a place shows one tool window at a time: opening one hides the other.
- `viewMode` is `dockPinned`, `dockUnpinned` (hides when something else is used), `undock` (the same, and lies over the
  center), `float` (a window above the main one) or `window` (one like any other). In a web page, the last two are `undock`.
- Buttons and titles can be dragged to another side or place, or out of the window to float. The title of a
  floating one can be dragged back. The bars between resize, and a right click or the gear has the rest.
- `shortcut` is a digit: Alt+1, or Command+1 on macOS, opens the tool window, focuses it, or hides it if it has the focus. Escape goes back to
  the center, Shift+Escape also hides the tool window, and Ctrl+Shift+F12 hides or restores all docked ones (`toggleToolWindows()`).
- `available` off takes away the button too, for one that has no use at the moment.
- `saveLayout()` gives a `Dictionary` that can be written as JSON, and `loadLayout(layout)` takes it. Tool windows
  are known by their `name`, so give them one. `layout_changed` says when to save.

A floating tool window is moved into a `Window` in the `DockContainer`, so its parent changes; `find` still finds it.
The [workbench](samples/workbench/assets/Main.fz) sample has all of this.

### Code editor

`CodeEdit` is a `TextEdit` for source code, with Godot's properties, methods and signals. All of it is
off until it is asked for:

```xml
<CodeEdit name="code" guttersDrawLineNumbers="true" guttersDrawFoldGutter="true" lineFolding="true"
	delimiterComments="//, /* */" indentAutomatic="true" autoBraceCompletionEnabled="true"
	codeCompletionEnabled="true" codeCompletionPrefixes="." lineLengthGuidelines="80, 100"/>
```

- **Gutters** show breakpoints, bookmarks, the executing line, line numbers and folds. A click sets a
  breakpoint, and Shift+click a bookmark. They stay with their lines while the text changes, and
  `breakpoint_toggled` tells of each line that gets or loses a breakpoint, also when it only moved.
- **Colors** come from a `syntaxHighlighter`, which any `TextEdit` takes: a `CodeHighlighter` has colors for keywords,
  numbers, symbols, functions, members and regions such as comments. Editors may share one.
- **Folding** hides indented blocks, long strings and comments, and code regions (`//region Name` to `//endregion`).
- **Completion** is up to the app: on `code_completion_requested`, call `addCodeCompletionOption` for each option,
  whatever is typed, and then `updateCodeCompletionOptions`. Ctrl+Space asks for it; to have it while typing, call
  `requestCodeCompletion` on `text_changed`. Enter puts the option in, and Tab also replaces the rest of the word.
- **Symbols**: with `symbolLookupOnClick`, Ctrl and the mouse over a word emit `symbol_validate`. Answer with
  `setSymbolLookupWordAsValid(true)`, and a click emits `symbol_lookup`.

```fizzle
code.onCodeCompletionRequested(() => {
	code.addCodeCompletionOption(CodeEdit.KIND_FUNCTION, "print()", "print()");
	code.updateCodeCompletionOptions(false);
});
```

Unlike Godot's, it has one caret, and `text_changed` comes at once rather than at the end of the frame.

### BXML

An element is a class; `sunaba.ui.Button` and `Button` are the same. An attribute is a property in
camelCase, with a value of its type: `text`, `12`, `true`, `x, y` for a Vector2, `#ff8000` for a
color, `80, 100` or `//, /* */` for an array, a name (`center`, `HorizontalAlignment.center`) or number for a choice, and a path for a
picture or a font. Paths may be relative to the BXML file. Text inside an element is its `text`.

These attributes are not properties:

| Attribute | |
|---|---|
| `fullRect="true"`, `layoutPreset="bottomRight"` | The anchors. `offsetLeft` and so on adjust them |
| `fontSize`, `fontColor` | Theme overrides |
| `separation`, `hSeparation`, `vSeparation` | The gaps in a container |
| `margin="8"` or `"left, top, right, bottom"` | A `MarginContainer`'s margins, or `marginLeft` and so on |
| `tabTitle` | The title of a `TabContainer`'s page |
| `buttonGroup="name"` | Buttons with the same name are one group |
| `theme="Dark Red"` | A theme for this control and those in it |

`MenuButton`, `OptionButton` and `PopupMenu` take `<menuItem label="Open" id="1"/>` elements, which
may be `checkable`, `radioCheckable`, `checked`, `disabled` or a `separator`, and have an `icon` and
a `tooltip`. `<Widget src="Part.bxml"/>` puts one file in another. A mistake is an error with its
file and line, and leaves the widget as it was.

BXML is libsunaba's SUML under another name: apart from the root element, SUML files that use only
the controls above should load.

### Themes

The default themes are Sunaba's, light and dark, each with eleven other accent colors, with text in
Tahoma, or Lucida Grande on macOS. `ThemeDB.useTheme("System")` follows the system's setting and is the default;
`ThemeDB.getThemeNames()` lists the others. `ThemeDB.loadNamed` and `control.theme` give part of a
window its own theme, and `addThemeColorOverride` and its siblings change one control. `.tres` theme
files from Godot load too, as far as their resources are ones BubbleRT has.

`tools\import_theme.py` copies the themes from Sunaba again.

## Scenes

`bubblert://Scene.fz` adds a scene graph in the manner of Unity's, with libsunaba's components. A `SceneRoot` has
game objects, a `GameObject` has a name, children and components, and a component is a class that extends
`Behavior`. The [Renderer extension](#renderer-extension) draws the scene, under the user interface of the window it is in.

```
#import "bubblert://Scene.fz"

using BubbleRT.Core;
using BubbleRT.UI;
using BubbleRT.Scene;

class Spinner extends Behavior {
	var speed : Float = 90.0;
	func onUpdate(deltaTime : Float) : Void { transform.rotateY(Angle.toRadians(speed * deltaTime)); }
}

var scene := new SceneRoot();
var eye := new GameObject("Eye");
eye.addComponent(SpatialTransform).position = new Vector3(0, 1, 4);
eye.addComponent(Camera);
scene.addGameObject(eye);

var box := new GameObject("Box");
box.addComponent(SpatialTransform);
box.addComponent(BoxMesh);
box.addComponent(MeshDisplay).material.albedoColor = new Color(1, 0.5, 0);
box.addComponent(Spinner).speed = 45;
scene.addGameObject(box);

var sun := new GameObject("Sun");
sun.addComponent(SpatialTransform).rotationDegrees = new Vector3(-50, 30, 0);
sun.addComponent(DirectionalLight);
scene.addGameObject(sun);

var tree := new SceneTree();
tree.root.addChild(scene);
tree.run();
```

- **Game objects.** `addComponent(Type)`, `getComponent(Type)` (which finds subclasses too),
  `getComponentInChildren`, `getComponentInParent`, `removeComponent`, `addChild`, `setParent(parent, keepGlobalTransform)`,
  `find("Arm/Hand")` and `destroy()`. An object with `active` off is out of the scene, with all that is in it;
  `enabled` does the same to one component.
- **Behaviors.** Override `onInit` (when it is added), `onEnterTree`, `onEnable`, `onStart` (once, when it is first
  live), `onPhysicsUpdate` (`scene.physicsTicksPerSecond` times a second, 60 by default), `onUpdate`, `onLateUpdate`, `onInput`,
  `onDisable`, `onExitTree` and `onEnd`. They have `gameObject`, `scene`, `transform` and `transform2D`.
- **Input.** `onInput` gets what the user interface did not use. `scene.isKeyPressed(Key.LEFT)`,
  `scene.isMouseButtonPressed(1)` and `scene.getMousePosition()` say how things are now.

| Component | libsunaba's | |
|---|---|---|
| `SpatialTransform` | `Entity3D` | Where an object is in 3D: `position`, `rotation` (radians) and `scale`, relative to the objects above, and `globalPosition` and so on. Y is up and -Z is forward |
| `Camera` | the same | `fov` or, without perspective, `size`; `projectRayNormal(point)` and `unprojectPosition(point)` |
| `MeshDisplay` | the same | Draws its `mesh`, or the one of a `BoxMesh`, `SphereMesh`, `PlaneMesh` or `QuadMesh` on the object, with a `StandardMaterial3D` |
| `DirectionalLight`, `WorldEnvironment` | the same | The light, and the background and ambient light |
| `CanvasTransform` | `Entity2D` | Where an object is in 2D, in pixels from the top left |
| `Sprite2D`, `Camera2D` | the same | A picture or a frame of a sheet, and what the window shows. `zIndex` is the order |
| `UiDocument` | the same | A BXML file or `Widget` over the scene |
| `AudioSource` | the same | A PCM WAV file, played by SDL. Call `SDL12.openAudio()` first |

Positions, rotations and transforms are given out as copies: write `transform.position = p`, as setting
`transform.position.x` changes only the copy. For drawing of your own, extend `Visual3D` or `Visual2D` and call `Renderer` in `draw()`.

### Physics

Bodies in a scene fall, collide and are pushed about, by [Box3D](https://box3d.org) in the Box3D extension. A body has the
shapes on its object and on the objects below it, and `scene.physics` advances after every `onPhysicsUpdate`.

```
var ground := new GameObject("Ground");
ground.addComponent(StaticBody);
ground.addComponent(WorldBoundaryShape);
scene.addGameObject(ground);

var crate := new GameObject("Crate");
crate.addComponent(SpatialTransform).position = new Vector3(0, 5, 0);
crate.addComponent(BoxMesh);
crate.addComponent(MeshDisplay);
crate.addComponent(BoxShape);
var body := crate.addComponent(RigidBody);
body.mass = 10;
body.onBodyEntered((other) => print("hit " + other.gameObject.name));
scene.addGameObject(crate);
```

| Component | |
|---|---|
| `RigidBody` | Moved by the physics: `mass`, `linearVelocity`, `gravityScale`, `linearDamp`, `lockRotation`, `freeze`, `applyCentralImpulse(v)`, `applyForce(v, at)` and so on |
| `StaticBody` | Stays where it is. With a `constantLinearVelocity` it is a conveyor belt |
| `AnimatableBody` | A lift or door: move its transform in `onPhysicsUpdate`, and it pushes what is in the way |
| `CharacterBody` | A player: set its `velocity` and call `moveAndSlide()` in `onPhysicsUpdate`, then ask `isOnFloor()`. It moves as a capsule that fits in its first shape, and does not push bodies |
| `Area` | Tells what bodies are in it: `onBodyEntered`, `onBodyExited`, `getOverlappingBodies()` |
| `BoxShape`, `SphereShape`, `CapsuleShape`, `CylinderShape`, `ConvexShape` | What a body is to others, apart from how it looks |
| `ConcaveShape`, `WorldBoundaryShape` | Triangles, for a `StaticBody` only, and a floor without an end |
| `RayCast` | What is on a line from the object |

They have libsunaba's names and, for the most part, Godot's meaning: a `PhysicsMaterial` has `friction` and `bounce`, and two things
meet if the `collisionMask` of either has a layer of the other's `collisionLayer`. There are 31 layers.
`scene.physics` has the `gravity`, and `castRay(from, to)`, `overlapSphere(center, radius)` and `overlapBox(center, size)`.
Without a scene, use the `Box3D` class of `bubblert://BubbleRT.fz`. The [Tumble](samples/tumble/assets/Main.fz)
sample is a pyramid of crates to knock over.

`BubbleRT/box3d-lite` is Box3D 0.2.0, changed so that Visual C++ 2008 can compile it as C++03, while other compilers still take
it as C. [Its notes](BubbleRT/box3d-lite/vc2008/README.md) tell how. It gives the same results as Box3D does elsewhere.

### Scene files

`new SceneFile("app://Level.vscn").instance()` makes a scene of a file, and
`new Prefab("app://Coin.vpfb").instance()` a game object. `SceneFile.create(scene).save(path)` and
`Prefab.create(object, path).save()` write them. They are libsunaba's formats, in JSON (which a build packs
as MessagePack). A scene keeps a prefab as its path and what its own components have changed.

A behavior is saved by the full name of its class, with what `getData()` returns, and `setData(data)` gets that back.
`setProperty` and `getProperty` help with vectors, colors and such:

```
func getData() : Dictionary<String, Any> {
	var data := super.getData();
	setProperty(data, "target", target);
	return data;
}
func setData(data : Dictionary<String, Any>) : Void { target = getProperty(data, "target", target); }
```

Components that are not here are left out, with a message. The [Coin Garden](samples/coin_garden/assets/Main.fz) sample
is a small game with a scene file, a prefab, a HUD and sound:

```powershell
.\build\BubbleRT.exe build samples\coin_garden\coin_garden.fzproj
.\build\BubbleRT.exe run samples\coin_garden\bin\coin_garden.fzx
```

## Tests

`tests/test_main.cpp` covers the core, the packaging code and the IoInterface classes. It also runs
`tests/lua/*.lua` against the bindings, then builds and runs the sample projects in
`tests/projects`: a Lua app, which uses `__ioManager` with a library (`hello_lib.fzl`) and
`user://`, a fizzle app on the core library, one on the UI library, and one on the scene library. `tests/lua/test_ui.lua` checks
layout, input, editing, menus and BXML in a window that is never opened, and `tests/lua/test_dock.lua` does the same for tool windows,
as `tests/lua/test_code_edit.lua` does for the code editor.

The native extension tests load the sample extension as an installed one
(`build\test_extensions`). They use its classes from C++ (`ClassDB`) and from Lua
(`tests/lua/test_extension.lua`). They also run `tests/projects/hello_ext`, an app package that
carries its own build of the sample, and check unloading and objects that outlive their
extension. Without the DLLs, these tests are skipped.

`build.bat test` (or `build.sh test`) also runs `tests/extensions/sdl12.lua` with SDL's dummy video and audio
drivers to exercise the installed extension without opening a window or a sound device. It then
runs `tests/extensions/renderer.lua`, which draws on every backend in hidden windows and checks
the pixels: edges, text, blending, texture orientation, transforms, depth, lighting and culling. Backends
that cannot start on the machine are skipped, but at least one must run. `tests/extensions/scene` does the same with scenes,
and `tests/extensions/physics` tests physics without a window.

`build_web.py test` runs the core, SDL and physics tests as WebAssembly in the Node that comes with Emscripten. The others
need a browser: after `python build_web.py serve`, open `http://localhost:8080/?app=tests/renderer.lua`, then
`ui_windows.lua` and `sdl12.lua`, and each again with `&build=asyncify` and `&build=basic`. The Output pane has an `ok` line for each one that
passed.

`build_3ds.py test` makes the same tests as `.3dsx` files in `build/3ds/tests`, to run on a 3DS or in an emulator. Each writes
`sdmc:/3ds/BubbleRT/log.txt`, which ends in `exit code 0` if it passed. `core.3dsx` takes several minutes, as it compiles
on the device.

## Not done yet

- Physics has no joints, vehicles, soft bodies, axis locks or areas that change gravity.
- Scenes have one light, and no animation, quaternions, model files or sound that depends on where it is.
- Packages do not record the libraries they need: `"libraries"` is used at build time only,
  and running an app mounts the installed and `--lib` libraries.
- Script classes (`NativeObject.new` with a script type other than 0) and Sunaba's other API
  classes are not implemented. Of its `sunaba.ui`, there is no `Tree`, `RichTextLabel`,
  `GraphEdit`, color picker, dialogs or submenus. Text has no right-to-left layout or color emoji, and
  the UI is not scaled on high-DPI screens.
