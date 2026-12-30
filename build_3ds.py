#!/usr/bin/env python3
"""Builds BubbleRT for the Nintendo 3DS with devkitPro's devkitARM, on any system, into build/3ds:
BubbleRT.3dsx, which has the samples and a menu, for the Homebrew Launcher or an emulator, and
BubbleRT.cia, the same to install on a console with custom firmware.

    python build_3ds.py                      release build
    python build_3ds.py debug                debug build
    python build_3ds.py app <app.fzx> [-o <file.3dsx or .cia>] [--title <name>] [--author <name>]
                                             a .3dsx or .cia of one app (after a build)
    python build_3ds.py test                 release build, and the tests as .3dsx files in build/3ds/tests

devkitPro is found through %DEVKITPRO% (or $DEVKITPRO), in its usual folders, or with --devkitpro
<folder>. It needs the 3ds-dev packages. Packages are made by the BubbleRT of this system, from
build.bat or build.sh, or the one that --bubblert names.

A .cia also needs makerom (https://github.com/3DSGuy/Project_CTR/releases) and bannertool
(https://github.com/carstene1ns/3ds-bannertool/releases), in build/tools or on the PATH.
"""
import argparse
import concurrent.futures
import json
import os
import shutil
import struct
import subprocess
import sys
import wave
import zipfile
import zlib
from pathlib import Path

from build_web import compile_all, run, sources

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "BubbleRT"
LUA = SRC / "lua5.1.5-main" / "src"
SDL = SRC / "SDL-1.2-main"
BOX3D = SRC / "box3d-lite"
EXT = ROOT / "extensions"
BUILD = ROOT / "build"
OUT = BUILD / "3ds"
EXE = ".exe" if os.name == "nt" else ""

DEVKITPRO = None


def fail(message):
    sys.exit("build_3ds.py: " + message)


def find_devkitpro(folder):
    global DEVKITPRO
    candidates = [folder] if folder else [os.environ.get("DEVKITPRO"), "C:/devkitPro", "/opt/devkitpro"]
    # On Windows, %DEVKITPRO% may be a path of devkitPro's MSYS2, which only that understands.
    DEVKITPRO = next((Path(c) for c in candidates if c and (Path(c) / "devkitARM" / "bin").is_dir()), None)
    if not DEVKITPRO:
        fail("cannot find devkitPro. Install it (https://devkitpro.org) with 3ds-dev, then set DEVKITPRO or use --devkitpro <folder>.")
    if not (DEVKITPRO / "libctru" / "lib" / "libcitro3d.a").is_file():
        fail(f"{DEVKITPRO} has no citro3d. Install it with: pacman -S 3ds-dev")


def arm(name):
    return str(DEVKITPRO / "devkitARM" / "bin" / ("arm-none-eabi-" + name + EXE))


def tool(name):
    return str(DEVKITPRO / "tools" / "bin" / (name + EXE))


def find_cia_tool(name):
    """makerom or bannertool, which devkitPro does not have, or None."""
    file = BUILD / "tools" / (name + EXE)
    return str(file) if file.is_file() else shutil.which(name)


def missing_cia_tools():
    return [name for name in ("makerom", "bannertool") if not find_cia_tool(name)]


def check(command, **options):
    code, text = run(command, **options)
    if text.strip():
        print(text.rstrip())
    if code:
        sys.exit(1)


# ---------------------------------------------------------------- compiling

ARCH = ["-march=armv6k", "-mtune=mpcore", "-mfloat-abi=hard", "-mtp=soft"]


def make_shader(folder):
    """The vertex shader, as a header with its bytes."""
    source, binary, header = EXT / "3ds" / "ctr_shader.v.pica", folder / "ctr_shader.shbin", folder / "ctr_shader_shbin.h"
    folder.mkdir(parents=True, exist_ok=True)
    if header.is_file() and header.stat().st_mtime > source.stat().st_mtime:
        return
    check([tool("picasso"), "-o", binary, source])
    data = binary.read_bytes()
    header.write_text("static const unsigned char ctr_shader_shbin[] __attribute__((aligned(4))) = {"
            + ",".join(map(str, data)) + f"}};\nenum {{ ctr_shader_shbin_size = {len(data)} }};\n", encoding="utf-8")


def compile_program(debug, tests):
    """Compiles everything, and returns the objects of the program, and of the tests' (or None)."""
    objects = BUILD / "obj-3ds" / ("debug" if debug else "release")
    optimize = ["-O1", "-g", "-D_DEBUG"] if debug else ["-O2", "-DNDEBUG"]
    common = [*ARCH, *optimize, "-Wall", "-D__3DS__", "-mword-relocations", "-ffunction-sections", "-fdata-sections", "-Wno-psabi"]
    # On this system an enum is only as large as its values need. SDL cannot have that, and the core shares
    # enums with the extensions, so theirs are ints. libctru was compiled the system's way: what uses its
    # structs is too, and gives the others only ints.
    native = [*common, "-std=gnu11"]
    common = [*common, "-fno-short-enums"]
    # Lua is compiled as C++, so Lua errors unwind C++ destructors. The core is C++03, for Visual C++ 2008.
    cxx = [*common, "-std=gnu++03", "-Wno-deprecated-declarations", "-DLUAC_STR_SIZE_TYPE=size_t", f"-I{LUA}"]
    c = [*common, "-std=gnu11", f"-I{SRC / 'extension'}"]
    generated = objects / "generated"
    make_shader(generated)
    ctr = [f"-I{DEVKITPRO / 'libctru' / 'include'}", f"-I{generated}"]
    sdl = [*c, f"-I{EXT / 'sdl12'}", f"-I{SDL / 'include'}", f"-I{SDL}"]
    gcc, gpp = arm("gcc"), arm("g++")

    print("Compiling Lua 5.1...")
    core = compile_all(objects / "lua", gpp, [*cxx, "-w", "-x", "c++"], sources(LUA, without=("lua.c", "luac.c", "print.c")))
    print("Compiling BubbleRT...")
    core += compile_all(objects / "core", gpp, cxx,
            [f for d in ("core", "script", "io", "extension", "scene", "project") for f in sources(SRC / d, "*.cpp")])
    launcher = EXT / "3ds" / "ctr_main.cpp"
    main = compile_all(objects / "main", gpp, [*cxx, "-std=gnu++11", *ctr], [launcher])

    print("Compiling the extensions...")
    s = SDL / "src"
    ext = compile_all(objects / "sdl", gcc, [*sdl, "-w"], [
        *sources(s), *(f for d in ("events", "file", "stdlib", "cpuinfo", "video", "video/dummy", "cdrom/dummy",
            "joystick/dummy", "loadso/dummy", "thread/generic") for f in sources(s / d)),
        *(s / "audio" / f"SDL_{n}.c" for n in ("audio", "audiocvt", "audiodev", "mixer", "wave")),
        s / "cdrom" / "SDL_cdrom.c", s / "joystick" / "SDL_joystick.c", s / "thread" / "SDL_thread.c", s / "timer" / "SDL_timer.c"])
    ext += compile_all(objects / "sdl12", gcc, [*sdl, *ctr], [EXT / "sdl12" / "sdl12.c", EXT / "sdl12" / "sdl_3ds.c"])
    ext += compile_all(objects / "3ds", gcc, [*native, *ctr], [EXT / "3ds" / "ctr_host.c",
        *(EXT / "renderer" / f for f in ("rd_citro3d.c", "rd_3ds.c", "rd_font_3ds.c"))])
    ext += compile_all(objects / "renderer", gcc, c, [EXT / "renderer" / "renderer.c"])
    # Box3D mixes int and int32_t, which is a long here. They are the same but for their names.
    ext += compile_all(objects / "box3d", gcc,
            [*c, "-Wno-incompatible-pointer-types", "-fno-strict-aliasing", "-ffp-contract=off", "-DBOX3D_DISABLE_SIMD", f"-I{BOX3D / 'include'}", f"-I{BOX3D / 'src'}"],
            [*sources(BOX3D / "src"), EXT / "box3d" / "box3d_ext.c"])

    def static(name, extensions):
        listed = " ".join(f"X({e}, {entry})" for e, entry in extensions)
        return compile_all(objects / name, gpp, [*cxx, f"-DSTATIC_EXTENSIONS={listed}"], [EXT / "web" / "static_extensions.cpp"])

    program = [*main, *core, *ext, *static("static", [(n, n + "_extension_init") for n in ("renderer", "sdl12", "box3d")])]
    if not tests:
        return program, None
    source = ROOT / "tests" / "extensions" / "sample" / "sample.c"
    test = compile_all(objects / "sample", gcc, c, [source])
    test += compile_all(objects / "sample_pkg", gcc,
            [*c, '-DSAMPLE_PREFIX="Pkg"', "-Dsample_extension_init=sample_pkg_extension_init"], [source])
    test += compile_all(objects / "test_main", gpp, [*cxx, "-Dmain=bubblert_tests_main"], [ROOT / "tests" / "test_main.cpp"])
    test += compile_all(objects / "test_launcher", gpp, [*cxx, "-std=gnu++11", *ctr, "-DBUBBLERT_TESTS"], [launcher])
    test += static("static_test", [(n, n + "_extension_init") for n in ("sample", "sample_pkg")])
    return program, [*test, *core]


def link(output, objects):
    """Links a program, unless it is newer than its objects."""
    if output.is_file() and all(o.stat().st_mtime <= output.stat().st_mtime for o in objects):
        return
    output.parent.mkdir(parents=True, exist_ok=True)
    # Windows' command lines are too short for all of the objects.
    response = Path(str(output) + ".rsp")
    response.write_text("\n".join('"' + str(o).replace("\\", "/") + '"' for o in objects), encoding="utf-8")
    check([arm("g++"), "-specs=3dsx.specs", *ARCH, "-g", f"@{response}", "-Wl,--gc-sections,--no-enum-size-warning",
        f"-L{DEVKITPRO / 'libctru' / 'lib'}", "-lcitro3d", "-lctru", "-lm", "-o", output])


# ---------------------------------------------------------------- packages

def find_bubblert(path):
    """The BubbleRT that runs on this system, to make packages with."""
    candidates = [path] if path else [BUILD / ("BubbleRT" + EXE)]
    found = next((Path(c).resolve() for c in candidates if Path(c).is_file()), None)
    if not found:
        fail("packages are made by this system's BubbleRT. Run build.bat or build.sh first, or name one with --bubblert <file>.")
    return found


def find_compiler():
    compiler = next((f for f in (ROOT.parent / "fizzle" / "bin" / "fizzle.lua", BUILD / "fizzle.lua") if f.is_file()), None)
    return compiler or fail("cannot find the fizzle compiler, fizzle.lua, in ../fizzle/bin or build")


def pack(bubblert, project, output, libraries):
    env = {**os.environ, "BUBBLERT_FIZZLE": str(find_compiler()), "BUBBLERT_LIBRARIES": str(libraries)}
    code, text = run([bubblert, "build", project, "-o", output], env=env)
    if code:
        print(text.rstrip())
        fail(f"cannot pack {project}")


def root_url(package):
    with zipfile.ZipFile(package) as z:
        header = json.loads(z.read("header.json"))
        return header, header.get("rootUrl") or "app://"


def precompile(bubblert, package, runtime, folder):
    """The fizzle compiler needs a minute or so on a 3DS, and more memory than an Old 3DS has. So its work is done
    here, and BubbleRT uses it if the files are still the same: see fizzle_run_compiled in project/fizzle_host.cpp."""
    header, url = root_url(package)
    if header.get("runtime") != "fizzle":
        return
    entry = url + header["luabin"]
    work = OUT / "precompile" / package.stem
    shutil.rmtree(work, ignore_errors=True)
    for p in [package, *sorted((runtime / "libraries").glob("*.fzl"))]:
        with zipfile.ZipFile(p) as z:
            z.extractall(work / root_url(p)[1].removesuffix("://"))
    compiler = runtime / "fizzle.lua"
    raw = work / "compiled"
    check([bubblert, EXT / "3ds" / "precompile.lua", compiler, work, entry, raw])
    data, at = raw.read_bytes(), 0

    def take():
        nonlocal at
        end = data.index(b"\n", at)
        size = int(data[at:end])
        at = end + 1 + size
        return data[end + 1:at]

    def crc(content):
        return b"%08x" % zlib.crc32(content)

    paths = [take() for _ in range(int(take()))]
    strings = [b"fizzle compiled 1", crc(compiler.read_bytes()), b"%d" % (2 * len(paths))]
    for path in paths:
        file = work / path.decode().replace("://", "/")
        strings += [path, crc(file.read_bytes()) if file.is_file() else b"-"]
    source = (work / entry.replace("://", "/")).read_bytes()
    folder.mkdir(parents=True, exist_ok=True)
    (folder / (crc(entry.encode() + b"\n" + source).decode() + ".fzc")).write_bytes(
            b"".join(b"%d\n" % len(t) + t for t in strings) + data[at:])


def make_runtime(bubblert):
    """What every .3dsx has in its RomFS."""
    folder = OUT / "runtime"
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "libraries").mkdir(parents=True)
    shutil.copy2(find_compiler(), folder / "fizzle.lua")
    for name in ("renderer", "sdl12", "box3d"):
        (folder / "extensions" / name).mkdir(parents=True)
        shutil.copy2(EXT / name / f"{name}.fzext", folder / "extensions" / name)
    shutil.copy2(SDL / "COPYING", folder / "extensions" / "sdl12")
    shutil.copy2(BOX3D / "LICENSE", folder / "extensions" / "box3d")
    pack(bubblert, ROOT / "lib" / "bubblert" / "bubblert.fzproj", folder / "libraries" / "bubblert.fzl", folder / "libraries")
    return folder


def ico_bitmap(size):
    """A picture of bubblert.ico: its rows, from the top down, of (red, green, blue, alpha)."""
    ico = (ROOT / "bubblert.ico").read_bytes()
    entries = [struct.unpack_from("<BBBBHHII", ico, 6 + 16 * i) for i in range(struct.unpack_from("<H", ico, 4)[0])]
    at = next((e[7] for e in entries if e[0] == size and e[5] == 32 and ico[e[7]] == 40), None)
    if at is None:
        fail(f"bubblert.ico has no {size}x{size} bitmap of 32 bits")
    rows = []
    for y in reversed(range(size)): # From the bottom up, after a header of 40 bytes.
        row = ico[at + 40 + y * size * 4:][:size * 4]
        rows.append([(row[x + 2], row[x + 1], row[x], row[x + 3]) for x in range(0, size * 4, 4)])
    return rows


def write_png(path, rows):
    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    width, channels = len(rows[0]), len(rows[0][0])
    data = b"".join(b"\0" + bytes(c for pixel in row for c in pixel) for row in rows)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, len(rows), 8, 6 if channels == 4 else 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(data)) + chunk(b"IEND", b""))


def make_icon(folder):
    """The icon as a PNG, on white: an SMDH has no transparency."""
    icon = folder / "icon.png"
    write_png(icon, [[tuple((c * p[3] + 255 * (255 - p[3])) // 255 for c in p[:3]) for p in row] for row in ico_bitmap(48)])
    return icon


def make_banner_sound(path):
    """The part of 3ds-splash.wav around its peak: the HOME Menu wants stereo, and at most 3 seconds."""
    start, length, fade_in, fade_out = 2.7, 2.9, 0.15, 0.8
    with wave.open(str(ROOT / "3ds-splash.wav")) as w:
        rate = w.getframerate()
        if w.getnchannels() != 2 or w.getsampwidth() != 2:
            fail("3ds-splash.wav must be stereo, of 16 bits")
        w.setpos(min(int(start * rate), max(0, w.getnframes() - int(length * rate))))
        data = w.readframes(int(length * rate))
    samples = struct.unpack(f"<{len(data) // 2}h", data)
    frames = len(samples) // 2
    faded = [int(v * min(1, i // 2 / (fade_in * rate), (frames - 1 - i // 2) / (fade_out * rate))) for i, v in enumerate(samples)]
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(struct.pack(f"<{len(faded)}h", *faded))


def make_banner(folder):
    """What the HOME Menu shows and plays for the selected app: the icon, and a piece of music."""
    image, sound, banner = folder / "banner.png", folder / "banner.wav", folder / "banner.bnr"
    side = [(0, 0, 0, 0)] * 64
    write_png(image, [side + row + side for row in ico_bitmap(128)]) # It must be 256x128.
    make_banner_sound(sound)
    check([find_cia_tool("bannertool"), "makebanner", "-i", image, "-a", sound, "-o", banner])
    return banner


def make_cia(elf, output, romfs, smdh, title, app_id):
    """app_id: the console replaces an installed app by one with the same."""
    # Of the numbers for applications, those near the end, which few games have.
    unique = 0xE0000 + zlib.crc32(app_id.encode()) % 0x18000
    # An app's name in the system has 8 characters of ASCII. The HOME Menu shows the SMDH's.
    name = "".join(c for c in title if c.isascii() and c.isalnum())[:8] or "BubbleRT"
    check([find_cia_tool("makerom"), "-f", "cia", "-target", "t", "-exefslogo", "-rsf", EXT / "3ds" / "bubblert.rsf",
        "-elf", elf, "-icon", smdh, "-banner", make_banner(smdh.parent), "-o", output, f"-DTITLE={name}",
        f"-DROMFS={romfs.as_posix()}", f"-DUNIQUE_ID=0x{unique:05X}", f"-DTITLE_ID=0x00040000{unique:05X}00"])


def make_package(elf, outputs, runtime, files, title="BubbleRT", description="Runs fizzle apps", author="BubbleRT", app_id="BubbleRT"):
    """Makes .3dsx and .cia files. files: where each goes in the RomFS, and what it is, a file or a folder."""
    work = OUT / "packages" / outputs[0].stem
    shutil.rmtree(work, ignore_errors=True)
    romfs = work / "romfs"
    if runtime:
        shutil.copytree(runtime, romfs)
    for name, source in files.items():
        (romfs / name).parent.mkdir(parents=True, exist_ok=True)
        if source.is_dir():
            shutil.copytree(source, romfs / name, dirs_exist_ok=True)
        else:
            shutil.copy2(source, romfs / name)
    smdh = work / "app.smdh"
    check([tool("smdhtool"), "--create", title, description, author, make_icon(work), smdh], stdin=subprocess.DEVNULL)
    for output in outputs:
        output.parent.mkdir(parents=True, exist_ok=True)
        if output.suffix.lower() == ".cia":
            make_cia(elf, output, romfs, smdh, title, app_id)
        else:
            check([tool("3dsxtool"), elf, output, f"--smdh={smdh}", f"--romfs={romfs}"])
        print(f"Built {output}")


def build(debug, tests, bubblert):
    bubblert = find_bubblert(bubblert)
    program, test_program = compile_program(debug, tests)
    print("Linking...")
    elf = OUT / "BubbleRT.elf"
    link(elf, program)
    runtime = make_runtime(bubblert)
    print("Packing the samples...")
    samples = OUT / "samples"
    samples.mkdir(exist_ok=True)
    projects = sorted((ROOT / "samples").glob("*/*.fzproj"))
    compiled = OUT / "compiled"
    shutil.rmtree(compiled, ignore_errors=True)

    def make_sample(project):
        package = samples / (project.stem + ".fzx")
        pack(bubblert, project, package, runtime / "libraries")
        precompile(bubblert, package, runtime, compiled)

    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        list(pool.map(make_sample, projects))
    missing = missing_cia_tools()
    outputs = [OUT / "BubbleRT.3dsx", *([] if missing else [OUT / "BubbleRT.cia"])]
    make_package(elf, outputs, runtime, {"samples": samples, "compiled": compiled})
    if missing:
        print(f"Made no .cia, as that needs {' and '.join(missing)}: see build_3ds.py --help")
    if not tests:
        return

    print("Making the tests...")
    folder, work = OUT / "tests", OUT / "test-files"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    test_elf = OUT / "tests.elf"
    link(test_elf, test_program)
    (work / "empty").touch()
    core = {
        "fizzle.lua": runtime / "fizzle.lua", "libraries": runtime / "libraries",
        "tests/lua": ROOT / "tests" / "lua", "tests/projects": ROOT / "tests" / "projects",
        "test_extensions/sample/sample.fzext": ROOT / "tests" / "extensions" / "sample" / "sample.fzext",
        "test_extensions/sample_pkg.static": work / "empty"}

    def make_test(name):
        if name == "core":
            return make_package(test_elf, [folder / "core.3dsx"], None, core, "BubbleRT core tests")
        app = work / f"{name}.fzx"
        if name in ("scene", "physics"):
            pack(bubblert, ROOT / "tests" / "extensions" / name / f"{name}.fzproj", app, runtime / "libraries")
            precompile(bubblert, app, runtime, work / f"{name}-compiled")
            files = {"app.fzx": app, "compiled": work / f"{name}-compiled"}
        else:
            files = {"app.lua": ROOT / "tests" / "extensions" / f"{name}.lua"}
        make_package(elf, [folder / f"{name}.3dsx"], runtime, files, f"BubbleRT {name} test")

    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        list(pool.map(make_test, ("core", "renderer", "sdl12", "ui_windows", "scene", "physics")))
    print(f"Run what is in {folder} on a 3DS or in an emulator. Each writes sdmc:/3ds/BubbleRT/log.txt, which ends in "
        '"exit code 0" if it passed.')


def make_app(package, output, title, author, bubblert):
    bubblert = find_bubblert(bubblert)
    package = Path(package)
    elf, runtime = OUT / "BubbleRT.elf", OUT / "runtime"
    if not elf.is_file() or not runtime.is_dir():
        fail("build first")
    if not package.is_file():
        fail(f"there is no {package}")
    output = Path(output) if output else package.with_suffix(".3dsx")
    if output.suffix.lower() == ".cia" and missing_cia_tools():
        fail(f"a .cia needs {' and '.join(missing_cia_tools())}: see build_3ds.py --help")
    title = title or package.stem
    compiled = OUT / "app-compiled"
    shutil.rmtree(compiled, ignore_errors=True)
    compiled.mkdir()
    precompile(bubblert, package, runtime, compiled)
    make_package(elf, [output], runtime, {"app.fzx": package, "compiled": compiled}, title, title, author or "BubbleRT",
        "app:" + (root_url(package)[0].get("name") or package.stem))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", nargs="?", choices=("debug", "test", "app"))
    parser.add_argument("package", nargs="?", help="for app: the .fzx file")
    parser.add_argument("-o", "--output", help="for app: the .3dsx or .cia file")
    parser.add_argument("--title", help="for app: its name on the console")
    parser.add_argument("--author", help="for app")
    parser.add_argument("--devkitpro", help="devkitPro's folder")
    parser.add_argument("--bubblert", help="this system's BubbleRT, to make packages with")
    args = parser.parse_args()
    find_devkitpro(args.devkitpro)
    if args.command == "app":
        if not args.package:
            fail("which app? Name a .fzx file.")
        return make_app(args.package, args.output, args.title, args.author, args.bubblert)
    build(args.command == "debug", args.command == "test", args.bubblert)


if __name__ == "__main__":
    main()
