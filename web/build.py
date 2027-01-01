#!/usr/bin/env python3
"""Builds the web pages into single files that open with a double click: build/web/index.html and draft.html.

Needs emscripten, which compiles the engine for the browser. Usage: web/build.py
"""
import base64
import gzip
import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
OUT = ROOT / "build" / "web"
sys.path.insert(0, str(ROOT / "i18n"))
import generate  # noqa: E402

ENGINE = "base c_api dither frame panel pfr render resample".split()
EXPORTS = "pf_default_options pf_image_create pf_image_free pf_image_width pf_image_height pf_image_begin pf_image_rows pf_image_encode pf_image_preview pf_alloc pf_free".split()


def engine():
    """The engine as one JavaScript file, compiled again only if core/ changed."""
    target = OUT / "engine.js"
    sources = [ROOT / "core" / "src" / f"{name}.cpp" for name in ENGINE]
    newest = max(path.stat().st_mtime for path in [*sources, *(ROOT / "core" / "include").rglob("*.h"), Path(__file__)])
    if not target.exists() or target.stat().st_mtime < newest:
        subprocess.run(
            ["em++", "-std=c++20", "-Oz", "-flto", "-ffp-contract=off", "-fno-exceptions", "-fno-rtti", f"-I{ROOT}/core/include", *map(str, sources), "-o", str(target),
             "-sSINGLE_FILE", "-sMODULARIZE", "-sEXPORT_NAME=photoframeEngine", "-sENVIRONMENT=web", "-sALLOW_MEMORY_GROWTH=1", "-sSTACK_SIZE=256KB", "-sFILESYSTEM=0",
             "-sEXPORTED_FUNCTIONS=" + ",".join("_" + name for name in EXPORTS), "-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP32,HEAPF32"],
            check=True, stdout=subprocess.DEVNULL)
    return target.read_text("utf-8")


def texts():
    """Texts of the pages, and those that the display uses for the same things."""
    wanted = ("display/problem.", "display/welcome.title")
    return {code: {key.split("/", 1)[1]: text for key, text in all_texts.items() if key.startswith(("web/",) + wanted)} for code, all_texts in generate.load().items()}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    read = lambda name: (HERE / "src" / name).read_text("utf-8")
    fonts = "".join(
        f"@font-face{{font-family:Ubuntu;font-weight:{weight};src:url(data:font/woff2;base64,{base64.b64encode((HERE / 'fonts' / name).read_bytes()).decode()})}}\n"
        for name, weight in (("regular.woff2", 400), ("bold.woff2", 700)))
    scripts = {"engine": engine() + read("engine.js"), "texts": "const TEXTS = " + json.dumps(texts(), ensure_ascii=False, separators=(",", ":")) + ";",
               "sample photos and pretend frame": read("scenes.js") + read("fake.js"), "pages": read("app.js")}
    page = read("index.html").replace("<!-- style -->", f"<style>\n{fonts}{read('style.css')}</style>")
    page = page.replace("<!-- scripts -->", "".join(f"<script>\n{text}\n</script>\n" for text in scripts.values()))
    (OUT / "index.html").write_text(page, "utf-8")
    (OUT / "draft.html").write_text(read("draft.html"), "utf-8")
    size = lambda text: len(gzip.compress(text.encode(), 9)) / 1000
    for name, text in {**scripts, "style and fonts": fonts + read("style.css"), "everything": page}.items():
        print(f"{name:34}{size(text):7.1f} KB compressed")
    print(OUT / "draft.html")


if __name__ == "__main__":
    main()
