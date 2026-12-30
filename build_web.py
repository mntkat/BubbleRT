#!/usr/bin/env python3
"""Builds BubbleRT for WebAssembly with Emscripten, on any system, into build/web: a page that runs
.fzx apps, with the samples. What build.bat does on Windows and build.sh on macOS.

    python build_web.py          release build
    python build_web.py debug    debug build
    python build_web.py test     release build, then run the tests that need no browser
    python build_web.py serve    show build/web at http://localhost:8080 (does not build)

Emscripten is found through %EMSDK% (or $EMSDK), on the PATH, or with --emsdk <folder>.
"""
import argparse
import concurrent.futures
import functools
import http.server
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "BubbleRT"
LUA = SRC / "lua5.1.5-main" / "src"
SDL = SRC / "SDL-1.2-main"
BOX3D = SRC / "box3d-lite"
EXT = ROOT / "extensions"
BUILD = ROOT / "build"
SITE = BUILD / "web"  # What a web server is given.
NODE_DIR = BUILD / "web-node"  # Programs that Node runs: to pack projects, and the tests.

EMSCRIPTEN = None  # Its folder, or None for the PATH.
ENV = dict(os.environ)


def fail(message):
    sys.exit("build_web.py: " + message)


def find_emscripten(emsdk):
    global EMSCRIPTEN
    emsdk = emsdk or os.environ.get("EMSDK")
    if emsdk:
        EMSCRIPTEN = Path(emsdk) / "upstream" / "emscripten"
        if not EMSCRIPTEN.is_dir():
            fail(f"there is no Emscripten in {emsdk}")
        config = Path(emsdk) / ".emscripten"
        if config.is_file():
            ENV.setdefault("EM_CONFIG", str(config))
    elif not shutil.which("emcc"):
        fail("cannot find Emscripten. Install the emsdk (https://emscripten.org), then set EMSDK or use --emsdk <folder>.")


def tool(name):
    if not EMSCRIPTEN:
        return shutil.which(name)
    for ending in (".exe", ".bat", "") if os.name == "nt" else ("",):
        if (EMSCRIPTEN / (name + ending)).is_file():
            return str(EMSCRIPTEN / (name + ending))
    fail(f"there is no {name} in {EMSCRIPTEN}")


def run(command, **options):
    done = subprocess.run([str(c) for c in command], env=options.pop("env", ENV), stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace", **options)
    return done.returncode, done.stdout


# ---------------------------------------------------------------- compiling

def is_current(obj):
    """Whether an object is newer than everything that it was made from."""
    deps = Path(str(obj) + ".d")
    if not obj.is_file() or not deps.is_file():
        return False
    # Make's syntax: "object: a.c b.h \", with "\ " for a space in a path.
    text = deps.read_text(encoding="utf-8").replace("\\\r\n", " ").replace("\\\n", " ").split(": ", 1)[-1]
    made = obj.stat().st_mtime
    for name in text.replace("\\ ", "\0").split():
        path = Path(name.replace("\0", " "))
        if not path.is_file() or path.stat().st_mtime > made:
            return False
    return True


def compile_all(folder, compiler, flags, sources):
    """Compiles what changed, several at once, and returns all the objects. An object is named after
    its source and the folder that is in. All are made again when the flags change."""
    folder.mkdir(parents=True, exist_ok=True)
    stamp = folder / "flags"
    wanted = "\n".join([compiler, *map(str, flags)])
    fresh = stamp.is_file() and stamp.read_text(encoding="utf-8") == wanted
    objects, jobs = [], []
    for source in sources:
        obj = folder / source.parent.name / (source.name + ".o")
        objects.append(obj)
        if not fresh or not is_current(obj):
            obj.parent.mkdir(exist_ok=True)
            obj.unlink(missing_ok=True)
            jobs.append([compiler, *flags, "-MMD", "-MF", str(obj) + ".d", "-c", source, "-o", obj])
    stamp.write_text(wanted, encoding="utf-8")
    failed = False
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as pool:
        for code, output in pool.map(run, jobs):
            if output.strip():
                print(output.rstrip())
            failed = failed or code != 0
    if failed:
        sys.exit(1)
    return objects


def sources(folder, pattern="*.c", without=()):
    return [f for f in sorted(folder.glob(pattern)) if f.name not in without]


def link(output, objects, flags, libraries=()):
    """Links a program, unless it is newer than its objects and was linked with the same flags."""
    inputs = [*objects, *libraries]
    flags = [*flags, *(a for f in libraries for a in (("--pre-js", f) if f.name == "node_mounts.js" else ("--js-library", f)))]
    stamp = Path(str(output) + ".flags") if NODE_DIR in output.parents else BUILD / "obj-web" / (output.name + ".flags")
    wanted = "\n".join(map(str, [*flags, *objects]))
    if (output.is_file() and stamp.is_file() and stamp.read_text(encoding="utf-8") == wanted
            and all(f.stat().st_mtime <= output.stat().st_mtime for f in inputs)):
        return
    output.parent.mkdir(parents=True, exist_ok=True)
    stamp.parent.mkdir(parents=True, exist_ok=True)
    # Windows' command lines are too short for all of the objects.
    response = Path(str(stamp) + ".rsp")
    response.write_text("\n".join('"' + str(o).replace("\\", "/") + '"' for o in objects), encoding="utf-8")
    code, text = run([tool("em++"), f"@{response}", *flags, "-o", output])
    if text.strip():
        print(text.rstrip())
    if code:
        output.unlink(missing_ok=True)
        sys.exit(1)
    stamp.write_text(wanted, encoding="utf-8")


# ---------------------------------------------------------------- Node

def node(program, *args, work="work", **env):
    """Runs a program in Node, which sees this repository as /repo, but with a build folder of its own."""
    work = NODE_DIR / work
    work.mkdir(parents=True, exist_ok=True)
    mounts = {"/repo": str(ROOT), "/repo/build": str(work), "/web": str(SITE), "/node": str(NODE_DIR)}
    return run([find_node(), NODE_DIR / program, *args],
            env={**ENV, "BUBBLERT_MOUNTS": json.dumps(mounts), "BUBBLERT_HOME": "/web/runtime", **env})


@functools.lru_cache
def find_node():
    path = shutil.which("node")
    if path:
        return path
    code, text = run([tool("em-config"), "NODE_JS"])
    return text.strip().splitlines()[-1].strip("[]'\"") if code == 0 and text.strip() else fail("cannot find Node")


def pack(project, output):
    code, text = node("bubblert.js", "build", "/repo/" + project.relative_to(ROOT).as_posix(),
            "-o", "/web/" + output.relative_to(SITE).as_posix())
    if code:
        print(text.rstrip())
        fail(f"cannot pack {project}")


# ---------------------------------------------------------------- the build

def exceptions(basic):
    return "-fexceptions" if basic else "-fwasm-exceptions"


# Binaryen's pass for this gets the largest int and unsigned wrong, so it is only for Emscripten's libraries.
BASIC_CODE = ["-mno-nontrapping-fptoint", "-mno-bulk-memory", "-mno-bulk-memory-opt"]


def compile_program(debug, basic):
    """Compiles everything, and returns the objects of the site's program, and of Node's two."""
    objects = BUILD / "obj-web" / (("debug" if debug else "release") + ("_basic" if basic else ""))
    kind = " for older browsers" if basic else ""
    optimize = ["-O0", "-g", "-D_DEBUG"] if debug else ["-O2", "-DNDEBUG"]
    # Lua is compiled as C++, so Lua errors unwind C++ destructors. The core is C++03, for Visual C++ 2008.
    common = [*optimize, "-Wall", exceptions(basic), *(BASIC_CODE if basic else [])]
    cxx = [*common, "-std=gnu++03", "-Wno-deprecated-declarations", "-DLUA_USE_POSIX", "-DLUAC_STR_SIZE_TYPE=size_t", f"-I{LUA}"]
    c = [*common, "-std=gnu11", f"-I{SRC / 'extension'}"]
    sdl = [*c, f"-I{EXT / 'sdl12'}", f"-I{SDL / 'include'}", f"-I{SDL}"]
    emcc, empp = tool("emcc"), tool("em++")

    print(f"Compiling Lua 5.1{kind}...")
    core = compile_all(objects / "lua", empp, [*cxx, "-w", "-x", "c++"], sources(LUA, without=("lua.c", "luac.c", "print.c")))
    print(f"Compiling BubbleRT{kind}...")
    core += compile_all(objects / "core", empp, cxx,
            [f for d in ("core", "script", "io", "extension", "scene", "project") for f in sources(SRC / d, "*.cpp")])
    main, test_main = compile_all(objects / "main", empp, cxx, [SRC / "main.cpp", ROOT / "tests" / "test_main.cpp"])

    print(f"Compiling the extensions{kind}...")
    s = SDL / "src"
    ext = compile_all(objects / "sdl", emcc, [*sdl, "-w"], [
        *sources(s), *(f for d in ("events", "file", "stdlib", "cpuinfo", "video", "video/dummy", "cdrom/dummy",
            "joystick/dummy", "loadso/dummy", "thread/generic") for f in sources(s / d)),
        *(s / "audio" / f"SDL_{n}.c" for n in ("audio", "audiocvt", "audiodev", "mixer", "wave")),
        s / "cdrom" / "SDL_cdrom.c", s / "joystick" / "SDL_joystick.c", s / "thread" / "SDL_thread.c", s / "timer" / "SDL_timer.c"])
    ext += compile_all(objects / "sdl12", emcc, sdl, [EXT / "sdl12" / "sdl12.c", EXT / "sdl12" / "sdl_web.c"])
    ext += compile_all(objects / "web", emcc, c, [EXT / "web" / "web_host.c"])
    renderer = compile_all(objects / "renderer", emcc, c,
            [EXT / "renderer" / f for f in ("renderer.c", "rd_gl.c", "rd_web.c", "rd_font_web.c")])
    # Without SIMD, which older browsers do not have, and with the same results in all of them.
    ext += compile_all(objects / "box3d", emcc,
            [*c, "-ffp-contract=off", "-DBOX3D_DISABLE_SIMD", f"-I{BOX3D / 'include'}", f"-I{BOX3D / 'src'}"],
            [*sources(BOX3D / "src"), EXT / "box3d" / "box3d_ext.c"])
    sample_source = ROOT / "tests" / "extensions" / "sample" / "sample.c"
    sample = compile_all(objects / "sample", emcc, c, [sample_source])
    sample += compile_all(objects / "sample_pkg", emcc,
            [*c, '-DSAMPLE_PREFIX="Pkg"', "-Dsample_extension_init=sample_pkg_extension_init"], [sample_source])

    def static(name, extensions):
        listed = " ".join(f"X({e}, {entry})" for e, entry in extensions)
        return compile_all(objects / name, empp, [*cxx, f"-DSTATIC_EXTENSIONS={listed}"], [EXT / "web" / "static_extensions.cpp"])

    sdl12 = ("sdl12", "sdl12_extension_init")
    box3d = ("box3d", "box3d_extension_init")
    site_static = static("static_site", [("renderer", "renderer_extension_init"), sdl12, box3d])
    node_static = static("static_node", [sdl12, box3d, ("sample", "sample_extension_init"), ("sample_pkg", "sample_pkg_extension_init")])

    for_node = [*core, *ext, *sample, *node_static]
    return [main, *core, *ext, *renderer, *site_static], [main, *for_node], [test_main, *for_node]


def build(debug):
    site, node_main, node_tests = compile_program(debug, False)
    basic_site, _, basic_tests = compile_program(debug, True)

    print("Linking...")
    linked = [*(["-O1", "-g", "-sASSERTIONS=1"] if debug else ["-O2"]), "-sALLOW_MEMORY_GROWTH=1",
        "-sINITIAL_MEMORY=64MB", "-sSTACK_SIZE=4MB", "-sEXIT_RUNTIME=1", "-sFORCE_FILESYSTEM=1", "-Wno-emcc"]
    # How a script's own loop lets the browser go on: by the compiler's means, or, faster, by the browser's
    # (JavaScript Promise Integration), in those that have it.
    asyncify = [exceptions(False), "-sASYNCIFY=1", "-sASYNCIFY_STACK_SIZE=1048576"]
    jspi = [exceptions(False), "-sJSPI=1"]
    # For browsers with little more than WebAssembly's first version, such as Pale Moon: exceptions go through
    # JavaScript, and what Emscripten's libraries have of later instructions is replaced.
    basic = [exceptions(True), *asyncify[1:], "-sWASM_BIGINT=0", "-Wno-deprecated", "-sINITIAL_MEMORY=32MB",
        # A 32-bit browser may set all of this aside for each app.
        "-sMAXIMUM_MEMORY=512MB",
        "-sBINARYEN_EXTRA_PASSES=--llvm-memory-copy-fill-lowering,--llvm-nontrapping-fptoint-lowering"]
    for_node = [*linked, "-sENVIRONMENT=node", "-lnodefs.js"]
    for_site = [*linked, "-sENVIRONMENT=web", "-sMODULARIZE=1", "-sEXPORT_ES6=1", "-sEXPORT_NAME=createBubbleRT", "-lidbfs.js",
        "-sINCOMING_MODULE_JS_API=arguments,preRun,print,printErr,stdin,onExit,onAbort,locateFile,noInitialRun,instantiateWasm"]
    exported = "-sEXPORTED_RUNTIME_METHODS=FS,ENV,IDBFS,callMain"
    libraries = [EXT / "web" / "web_host.js", EXT / "sdl12" / "sdl_web.js"]
    node_libraries = [*libraries, EXT / "web" / "node_mounts.js"]
    site_libraries = [*libraries, EXT / "renderer" / "rd_font_web.js"]
    runtime = SITE / "runtime"
    programs = [
        (NODE_DIR / "bubblert.js", node_main, [*for_node, *asyncify], node_libraries),
        (NODE_DIR / "bubblert_tests.js", node_tests, [*for_node, *asyncify], node_libraries),
        (NODE_DIR / "bubblert_tests_basic.js", basic_tests, [*for_node, *basic], node_libraries),
        (runtime / "bubblert_jspi.mjs", site, [*for_site, *jspi, exported], site_libraries),
        (runtime / "bubblert.mjs", site, [*for_site, *asyncify, exported + ",Asyncify"], site_libraries),
        (runtime / "bubblert_basic.mjs", basic_site, [*for_site, *basic, exported + ",Asyncify"], site_libraries),
    ]
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        list(pool.map(lambda p: link(*p), programs))

    # The runtime's own files, which player.js gives the program.
    compiler = next((f for f in (ROOT.parent / "fizzle" / "bin" / "fizzle.lua", BUILD / "fizzle.lua") if f.is_file()), None)
    if not compiler:
        fail("cannot find the fizzle compiler, fizzle.lua, in ../fizzle/bin or build")
    shutil.copy2(compiler, runtime / "fizzle.lua")
    for name in ("renderer", "sdl12", "box3d"):
        (runtime / "extensions" / name).mkdir(parents=True, exist_ok=True)
        shutil.copy2(EXT / name / f"{name}.fzext", runtime / "extensions" / name)
    shutil.copy2(SDL / "COPYING", runtime / "extensions" / "sdl12")
    shutil.copy2(BOX3D / "LICENSE", runtime / "extensions" / "box3d")
    (runtime / "libraries").mkdir(exist_ok=True)
    pack(ROOT / "lib" / "bubblert" / "bubblert.fzproj", runtime / "libraries" / "bubblert.fzl")

    print("Packing the samples...")
    (SITE / "samples").mkdir(exist_ok=True)
    projects = sorted((ROOT / "samples").glob("*/*.fzproj"))
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        list(pool.map(lambda p: pack(p, SITE / "samples" / (p.stem + ".fzx")), projects))
    (SITE / "samples" / "samples.json").write_text(json.dumps([p.stem for p in projects]), encoding="utf-8")
    for f in ("index.html", "player.js"):
        shutil.copy2(ROOT / "plugins" / "web" / f, SITE)
    shutil.copy2(ROOT / "BubbleRT.png", SITE)

    installed = NODE_DIR / "test_extensions" / "sample"
    installed.mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / "tests" / "extensions" / "sample" / "sample.fzext", installed)
    (NODE_DIR / "test_extensions" / "sample_pkg.static").touch()
    print(f"Built {SITE}")


def test():
    """The tests of the core, of physics, and of SDL without a screen. Those that need a browser are put on the site, to
    be opened there: index.html?app=tests/renderer.lua, for one."""
    shutil.copytree(ROOT / "tests" / "extensions", SITE / "tests", ignore=lambda folder, names: [n for n in names if not n.endswith(".lua")],
            dirs_exist_ok=True)
    shutil.copy2(SITE / "runtime" / "fizzle.lua", NODE_DIR)
    shutil.copytree(SITE / "runtime" / "libraries", NODE_DIR / "libraries", dirs_exist_ok=True)
    pack(ROOT / "tests" / "extensions" / "physics" / "physics.fzproj", SITE / "tests" / "physics.fzx")
    tests = {
        "core": lambda: node("bubblert_tests.js", "/repo/tests", BUBBLERT_HOME="/node"),
        "core, for older browsers": lambda: node("bubblert_tests_basic.js", "/repo/tests", work="work_basic", BUBBLERT_HOME="/node"),
        "sdl12": lambda: node("bubblert.js", "/repo/tests/extensions/sdl12.lua", SDL_VIDEODRIVER="dummy",
                BUBBLERT_EXTENSIONS="/web/runtime/extensions/sdl12"),
        "physics": lambda: node("bubblert.js", "run", "/web/tests/physics.fzx",
                BUBBLERT_EXTENSIONS="/web/runtime/extensions/box3d"),
    }
    failed = []
    with concurrent.futures.ThreadPoolExecutor(len(tests)) as pool:
        for name, (code, text) in zip(tests, pool.map(lambda t: t(), tests.values())):
            print(text.rstrip())
            if code:
                failed.append(name)
    if failed:
        fail("failed: " + ", ".join(failed))


def serve(port):
    if not (SITE / "index.html").is_file():
        fail("build first")

    class Handler(http.server.SimpleHTTPRequestHandler):
        extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
            ".mjs": "text/javascript", ".js": "text/javascript", ".wasm": "application/wasm"}

        def end_headers(self):
            self.send_header("Cache-Control", "no-cache")
            super().end_headers()

    # Only this computer can see it.
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), functools.partial(Handler, directory=SITE)) as server:
        print(f"http://localhost:{port}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", nargs="?", choices=("debug", "test", "serve"))
    parser.add_argument("--emsdk", help="the emsdk's folder")
    parser.add_argument("--port", type=int, default=8080, help="for serve")
    args = parser.parse_args()
    if args.command == "serve":
        return serve(args.port)
    find_emscripten(args.emsdk)
    build(args.command == "debug")
    if args.command == "test":
        test()


if __name__ == "__main__":
    main()
