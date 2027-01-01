#!/usr/bin/env python3
"""Builds the public website, in build/site: what Photo Frame is, its privacy policy, and the page that takes people back to
their frame after they sign in to Google.

Google asks for the first two before it lets an app out of its tests. The third is needed because Google only sends people back
to public addresses with https, and a frame at home has none. Nothing here knows about a single frame or a single person.
"""
import html
import json
import re
import shutil
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
OUT = ROOT / "build" / "site"
sys.path.insert(0, str(ROOT / "i18n"))
import generate  # noqa: E402

GITHUB = "https://github.com/sephiroth74/esp32-photo-frame"
LINKS = {"google": "https://myaccount.google.com/connections", "issues": GITHUB + "/issues"}
PUBLISHED = GITHUB + "/commits/gh-pages/"  # the branch that GitHub shows as a website
PAGES = {"home": "", "privacy": "privacy/"}
RULES = "default-src 'none'; img-src 'self'; style-src 'self'; font-src 'self'; script-src 'self'; base-uri 'none'; form-action 'none'"


def rich(text, links):
    """**bold** and [words](address), the only two things that the texts need."""
    text = re.sub(r"\{(\w+)\}", lambda found: links[found[1]], text)
    text = html.escape(text, quote=True)
    text = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", text)
    return re.sub(r"\[([^\]]+)\]\(([^)]+)\)", r'<a href="\2">\1</a>', text)


def fill(template, texts, values):
    template = re.sub(r"\{\{t:([\w.]+)\}\}", lambda found: rich(texts[found[1]], values), template)
    return re.sub(r"\{\{(\w+)\}\}", lambda found: values[found[1]], template)


def document(language, title, description, body, root, more=""):
    return f"""<!doctype html>
<html lang="{language}">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="{RULES}">
<meta name="referrer" content="no-referrer">
<title>{html.escape(title)}</title>
<meta name="description" content="{html.escape(description)}">{more}
<link rel="icon" href="{root}icon.png">
<link rel="stylesheet" href="{root}style.css">
<body>
{body}</body>
</html>
"""


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, "utf-8")


def images():
    render = Image.open(ROOT / "assets" / "render-004.png").convert("RGB")
    w, h = render.size
    high = int(h * .98)
    left = int(w * .47 - high * 1.25 / 2)  # the frame in the middle
    render.crop((left, 0, left + int(high * 1.25), high)).resize((1400, 1120), Image.LANCZOS).save(OUT / "frame.jpg", quality=84, optimize=True, progressive=True)
    Image.open(ROOT / "assets" / "icon.png").convert("RGBA").resize((96, 96), Image.LANCZOS).save(OUT / "icon.png", optimize=True)


def main():
    every = {code: {key.removeprefix("site/"): text for key, text in texts.items() if key.startswith("site/")} for code, texts in generate.load().items()}
    source = {name: (HERE / "src" / f"{name}.html").read_text("utf-8") for name in ("home", "privacy", "back")}
    OUT.mkdir(parents=True, exist_ok=True)
    for code, texts in every.items():
        other = next(name for name in every if name != code)
        for page, folder in PAGES.items():
            here = ("" if code == "en" else code + "/") + folder
            root = "../" * here.count("/")
            to = lambda language, target: (root + ("" if language == "en" else language + "/") + PAGES[target]) or "./"  # noqa: E731
            values = {"root": root, "github": GITHUB, "home": to(code, "home"), "privacy": to(code, "privacy"), "history": f"{PUBLISHED}{here}index.html", **LINKS}
            foot = (f'<footer>\n<nav><a href="{values["privacy"]}">{html.escape(texts["foot.privacy"])}</a><a href="{GITHUB}">GitHub</a>'
                    f'<a href="{to(other, page)}" hreflang="{other}" lang="{other}">{texts["language"]}</a></nav>\n<p>{html.escape(texts["foot.google"])}</p>\n</footer>\n')
            title = "Photo Frame" if page == "home" else f'{texts["privacy.title"]} - Photo Frame'
            write(OUT / here / "index.html", document(code, title, texts["home.description"], fill(source[page], texts, values) + foot, root))
    write(OUT / "back" / "index.html", document("en", every["en"]["back.title"], every["en"]["back.empty"], fill(source["back"], every["en"], {}), "../", '\n<meta name="robots" content="noindex">'))
    write(OUT / "back" / "texts.js", "const TEXTS = " + json.dumps(
        {code: {key.removeprefix("back."): text for key, text in texts.items() if key.startswith("back.")} for code, texts in every.items()}, ensure_ascii=False) + ";\n")
    shutil.copy(HERE / "src" / "back.js", OUT / "back" / "back.js")
    for name in ("home.js", "style.css", "drawing.png"):
        shutil.copy(HERE / "src" / name, OUT / name)
    for name in ("regular.woff2", "bold.woff2"):
        shutil.copy(ROOT / "web" / "fonts" / name, OUT / name)
    write(OUT / ".nojekyll", "")
    images()
    print(f"{OUT / 'index.html'}  {sum(f.stat().st_size for f in OUT.rglob('*') if f.is_file()) // 1024} KB in all")


if __name__ == "__main__":
    main()
