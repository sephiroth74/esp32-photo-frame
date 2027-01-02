#!/usr/bin/env python3
"""Builds the web pages into single files.

  web/build.py                  the draft, with a pretend frame: build/web/draft.html opens with a double click
  web/build.py --header FILE    the pages for the firmware, compressed, as a C++ header

The engine for the browser is web/engine/engine.js, already compiled. When core/ changes it is compiled again, if emscripten is
installed.
"""
import argparse
import base64
import gzip
import hashlib
import io
import json
import re
import shutil
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
OUT = ROOT / "build" / "web"
CORE = ROOT / "core"
sys.path.insert(0, str(ROOT / "i18n"))
import generate  # noqa: E402

ENGINE = "base c_api dither frame panel pfr render resample".split()
EXPORTS = "pf_default_options pf_image_create pf_image_free pf_image_width pf_image_height pf_image_begin pf_image_rows pf_image_open pf_image_preview pf_alloc pf_free".split()


def em_options():
    return ["-std=c++20", "-Oz", "-flto", "-ffp-contract=off", "-fno-exceptions", "-fno-rtti",
            "-sSINGLE_FILE", "-sMODULARIZE", "-sEXPORT_NAME=photoframeEngine", "-sENVIRONMENT=web", "-sALLOW_MEMORY_GROWTH=1", "-sSTACK_SIZE=256KB", "-sFILESYSTEM=0",
            "-sEXPORTED_FUNCTIONS=" + ",".join("_" + name for name in EXPORTS), "-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP32,HEAPF32"]


def fingerprint(sources):
    """Changes with the sources of the engine, with the headers they use and with how they are compiled."""
    files, waiting = set(), list(sources)
    while waiting:
        path = waiting.pop()
        if path in files:
            continue
        files.add(path)
        for name in re.findall(r'#include "([^"]+)"', path.read_text("utf-8")):
            waiting += [found for found in (CORE / "include" / name, CORE / "src" / name) if found.exists()][:1]
    digest = hashlib.sha256(" ".join(em_options()).encode())
    for path in sorted(files):
        digest.update(path.read_bytes())
    return digest.hexdigest()[:16]


def engine():
    """The engine as one JavaScript file."""
    target = HERE / "engine" / "engine.js"
    sources = [CORE / "src" / f"{name}.cpp" for name in ENGINE]
    first = f"// Compiled from core/ by web/build.py: do not edit. {fingerprint(sources)}\n"
    ready = target.read_text("utf-8") if target.exists() else ""
    if ready.startswith(first):
        return ready
    if not shutil.which("em++"):
        if not ready:
            sys.exit("web/build.py: emscripten is needed to compile the engine for the browser")
        print("web/build.py: core/ has changed, and without emscripten the web pages keep the previous engine", file=sys.stderr)
        return ready
    OUT.mkdir(parents=True, exist_ok=True)
    fresh = OUT / "engine.js"
    subprocess.run(["em++", *em_options(), f"-I{CORE}/include", *map(str, sources), "-o", str(fresh)], check=True, stdout=subprocess.DEVNULL)
    target.parent.mkdir(exist_ok=True)
    target.write_text(first + fresh.read_text("utf-8"), "utf-8")
    return target.read_text("utf-8")


def texts():
    """Texts of the pages, and those that the display uses for the same things."""
    wanted = ("display/problem.", "display/welcome.title", "display/sky.")
    return {code: {key.split("/", 1)[1]: text for key, text in every.items() if key.startswith(("web/",) + wanted)} for code, every in generate.load().items()}


def all_texts():
    return "const TEXTS = " + json.dumps(texts(), ensure_ascii=False, separators=(",", ":")) + ";"


def read(name):
    return (HERE / "src" / name).read_text("utf-8")


def assemble(scripts):
    """The page with everything inside, and what weighs on it apart from the scripts."""
    fonts = "".join(
        f"@font-face{{font-family:Ubuntu;font-weight:{weight};src:url(data:font/woff2;base64,{base64.b64encode((HERE / 'fonts' / name).read_bytes()).decode()})}}\n"
        for name, weight in (("regular.woff2", 400), ("bold.woff2", 700)))
    page = read("index.html").replace("<!-- style -->", f"<style>\n{fonts}{read('style.css')}</style>")
    page = page.replace("<!-- scripts -->", "".join(f"<script>\n{text}\n</script>\n" for text in scripts.values()))
    return page, fonts + read("style.css")


def icons():
    """The icon of the page in the browser, and the one that a phone puts among its apps: there it cannot be transparent."""
    from PIL import Image

    image = Image.open(HERE.parent / "assets" / "icon.png").convert("RGBA")
    margin = image.width // 12  # phones round the corners
    white = Image.new("RGBA", image.size, "white")
    white.alpha_composite(image.resize((image.width - 2 * margin,) * 2, Image.LANCZOS), (margin, margin))
    files = {}
    for name, source, size in (("icon.png", image, 96), ("apple-touch-icon.png", white, 180)):
        data = io.BytesIO()
        source.resize((size, size), Image.LANCZOS).quantize(64, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE).save(data, "PNG", optimize=True)
        files[name] = data.getvalue()
    return files


def write_header(path):
    page, _ = assemble({"engine": engine() + read("engine.js"), "texts": all_texts(), "frame": read("api.js"), "pages": read("files.js") + read("app.js")})
    data = gzip.compress(page.encode(), 9, mtime=0)
    content = "// Generated by web/build.py: do not edit.\n#pragma once\n#include <cstdint>\n\n"
    content += f"constexpr char kPageTag[] = \"\\\"{zlib.crc32(data):08x}\\\"\";\n"
    small = icons()
    for name, data in (("kPage", data), ("kIcon", small["icon.png"]), ("kTouchIcon", small["apple-touch-icon.png"])):
        content += f"constexpr uint8_t {name}[{len(data)}] = {{{','.join(map(str, data))}}};\n"
    generate.write_if_changed(path, content)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--header", type=Path, metavar="FILE")
    header = parser.parse_args().header
    if header:
        write_header(header)
        return
    OUT.mkdir(parents=True, exist_ok=True)
    scripts = {"engine": engine() + read("engine.js"), "texts": all_texts(), "sample photos and pretend frame": read("scenes.js") + read("fake.js"), "pages": read("files.js") + read("app.js")}
    page, style = assemble(scripts)
    (OUT / "index.html").write_text(page, "utf-8")
    for name, data in icons().items():
        (OUT / name).write_bytes(data)
    (OUT / "draft.html").write_text(read("draft.html"), "utf-8")
    size = lambda text: len(gzip.compress(text.encode(), 9)) / 1000
    for name, text in {**scripts, "style and fonts": style, "everything": page}.items():
        print(f"{name:34}{size(text):7.1f} KB compressed")
    print(OUT / "draft.html")


if __name__ == "__main__":
    main()
