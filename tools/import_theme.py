"""Copies Sunaba's UI theme into the bubblert library.

    python tools/import_theme.py <the Engine/Theme folder> [<output folder>]

Takes light.tres, dark.tres and their colored variants with the pictures they use. Text is in Tahoma,
or Lucida Grande on macOS.
Paths become bubblert://UI/Theme/..., and the pictures lose their metadata (edit histories and
color profiles, most of their size).
"""
import os
import re
import shutil
import struct
import sys

PREFIX = "res://Engine/Theme/"
TARGET = "bubblert://UI/Theme/"
COLORS = ["", "_blurple", "_cyan", "_green", "_grey", "_lightgreen", "_orange", "_pink", "_purple", "_red", "_teal", "_yellow"]
# BubbleRT's themes use the system's font for the interface (Tahoma, or Lucida Grande on macOS), and
# one monospaced font.
FONTS = {
    "NunitoSans-Regular.ttf": "Tahoma.tres",
    "NunitoSans-Bold.ttf": "TahomaBold.tres",
    "ConsoleSans-Bold.otf": "TahomaBold.tres",
    "FiraCode-Regular.ttf": "FragmentMono-Regular.ttf",
}
# System fonts, which are not copied. Without font_names they are BubbleRT's default for the system
# (Font::get_default_name).
SYSTEM_FONTS = {"fonts/Tahoma.tres": 400, "fonts/TahomaBold.tres": 700}
SYSTEM_FONT = """[gd_resource type="SystemFont" format=3]

[resource]
font_weight = %d
"""
KEEP_CHUNKS = (b"IHDR", b"PLTE", b"tRNS", b"IDAT", b"IEND")


def strip_png(data):
    out, at = [data[:8]], 8
    while at < len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        if kind in KEEP_CHUNKS:
            out.append(data[at:at + 12 + length])
        at += 12 + length
    return b"".join(out)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    source = sys.argv[1]
    here = os.path.dirname(os.path.abspath(__file__))
    output = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, "..", "lib", "bubblert", "assets", "UI", "Theme")
    todo = [base + color + ".tres" for base in ("light", "dark") for color in COLORS]
    done = set()
    total = 0
    while todo:
        name = todo.pop()
        if name in done:
            continue
        done.add(name)
        src, dst = os.path.join(source, name), os.path.join(output, name)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if name in SYSTEM_FONTS:
            with open(dst, "w", encoding="utf-8", newline="\n") as f:
                f.write(SYSTEM_FONT % SYSTEM_FONTS[name])
        elif name.endswith(".tres"):
            with open(src, encoding="utf-8") as f:
                text = f.read()
            for old, new in FONTS.items():
                text = text.replace(old, new)
            for path in re.findall(r'path="([^"]+)"', text):
                if not path.startswith(PREFIX):
                    sys.exit("%s uses %s, which is not in the theme's folder" % (name, path))
                # Scripts are known to the engine by path; the file itself is not needed.
                if not path.endswith(".gd"):
                    todo.append(path[len(PREFIX):])
            with open(dst, "w", encoding="utf-8", newline="\n") as f:
                f.write(text.replace(PREFIX, TARGET))
        elif name.endswith(".png"):
            with open(src, "rb") as f:
                data = strip_png(f.read())
            with open(dst, "wb") as f:
                f.write(data)
        else:
            shutil.copyfile(src, dst)
        total += os.path.getsize(dst)
    print("%d files, %d KB" % (len(done), total // 1024))


if __name__ == "__main__":
    main()
