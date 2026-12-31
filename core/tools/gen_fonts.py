#!/usr/bin/env python3
"""Genera pf_fonts.cpp, i font a 1 bit del display, dal font scelto per la compilazione. Richiede Pillow.

  gen_fonts.py --font ubuntu --ppi 128 --output CARTELLA

--font è il nome di una cartella in core/fonts, oppure il percorso di una cartella qualsiasi con dentro:
  regular.ttf   testi (va bene anche .otf)
  bold.ttf      titoli e codice; se manca si usa regular, in semigrassetto se il font è variabile

Le dimensioni sono in punti tipografici, quindi un testo è grande uguale su tutti i pannelli. Un font più largo di
Ubuntu viene ridotto quanto basta perché le schermate restino impaginate allo stesso modo.
"""
import argparse
import json
import sys
from pathlib import Path

try:
    from PIL import ImageFont
except ImportError:
    sys.exit(f"Per generare i font serve Pillow: {sys.executable} -m pip install pillow")

HERE = Path(__file__).resolve().parent
ASCII = [chr(c) for c in range(0x20, 0x7F)]
OTHERS = [chr(c) for c in range(0xA1, 0x100) if c != 0xAD] + list("–—‘’“”…€")
DIGITS = list("0123456789 -")
# ruolo, file, dimensione in punti, peso per i font variabili, caratteri
ROLES = (("title", "bold", 17, 600, ASCII + OTHERS), ("body", "regular", 12, 400, ASCII + OTHERS),
         ("small", "regular", 9.5, 400, ASCII + OTHERS), ("code", "bold", 26, 600, DIGITS))
SAMPLE = "Inquadra il codice con il telefono e collegati a questa rete. Press NEXT to close 0123456789"
SAMPLE_WIDTH = {"regular": 41.12, "bold": 42.09}  # larghezza di SAMPLE con Ubuntu, in unità della dimensione
LINE_HEIGHT, ASCENT = 1.15, 0.932                 # come Ubuntu: molti font hanno interlinee più larghe


def find_file(folder, name):
    for candidate in ([name] if name == "regular" else [name, "regular"]):
        for suffix in (".ttf", ".otf"):
            path = folder / (candidate + suffix)
            if path.is_file():
                return path
    sys.exit(f"Font incompleto: manca regular.ttf in {folder}")


def load(path, size, weight):
    font = ImageFont.truetype(str(path), size)
    try:
        axes = font.get_variation_axes()
    except OSError:  # font non variabile
        return font
    values = [weight if b"eight" in axis["name"] else axis["default"] for axis in axes]
    font.set_variation_by_axes([min(max(v, a["minimum"]), a["maximum"]) for v, a in zip(values, axes)])
    return font


def missing(font, char):
    """Il font disegna il segnaposto dei caratteri che non ha."""
    if char == " ":
        return False
    mask, other = font.getmask(char, mode="1"), font.getmask("\U0010FFFF", mode="1")
    return mask.size == other.size and bytes(mask) == bytes(other)


def render(font, char):
    mask, (left, top) = font.getmask2(char, mode="1", anchor="ls")
    w, h = mask.size
    pixels = [[1 if mask.getpixel((x, y)) else 0 for x in range(w)] for y in range(h)]
    while pixels and not any(pixels[0]):
        pixels.pop(0)
        top += 1
    while pixels and not any(pixels[-1]):
        pixels.pop()
    if not pixels:
        return 0, 0, 0, 0, b""
    first = min(row.index(1) for row in pixels if any(row))
    last = max(len(row) - row[::-1].index(1) for row in pixels if any(row))
    data = bytearray()
    for row in pixels:
        row = row[first:last] + [0] * (-(last - first) % 8)
        data += bytes(int("".join(map(str, row[i:i + 8])), 2) for i in range(0, len(row), 8))
    return last - first, len(pixels), left + first, top, bytes(data)


def texts():
    folder = HERE.parent.parent / "i18n"
    return "".join("".join(json.loads((folder / f"{code}.json").read_text("utf-8"))["display"].values()) for code in ("en", "it"))


def generate(folder, ppis):
    needed = set(texts()) | set(ASCII)
    out = ["// Generato da core/tools/gen_fonts.py: non modificare.", '#include "photoframe/font.h"', "", "namespace pf {", ""]
    for ppi in ppis:
        total = 0
        for role, name, points, weight, chars in ROLES:
            path = find_file(folder, name)
            scale = min(1, SAMPLE_WIDTH[name] / (load(path, 1000, weight).getlength(SAMPLE) / 1000))
            size = round(points * scale * ppi / 72)
            font = load(path, size, weight)
            absent = [c for c in chars if missing(font, c)]
            if needed.intersection(absent):
                sys.exit(f"{path}: mancano caratteri usati nei testi: {' '.join(sorted(needed.intersection(absent)))}")
            bits, glyphs = bytearray(), []
            for char in sorted(set(chars) - set(absent)):
                w, h, left, top, data = render(font, char)
                advance = round(font.getlength(char, mode="1"))
                if max(w, h, advance) > 255 or not (-128 <= top <= 127 and -128 <= left <= 127):
                    sys.exit(f"{path}: '{char}' è troppo grande a {ppi} PPI")
                glyphs.append(f"{{0x{ord(char):X},{w},{h},{left},{top},{advance},{len(bits)}}}")
                bits += data
            total += len(bits) + 12 * len(glyphs)
            ascent = min(font.getmetrics()[0], round(size * ASCENT))
            line = min(sum(font.getmetrics()), round(size * LINE_HEIGHT))
            out.append(f"static const Glyph k_{role}_{ppi}_glyphs[] = {{")
            out += ["  " + ",".join(glyphs[i:i + 6]) + "," for i in range(0, len(glyphs), 6)] + ["};"]
            out.append(f"static const uint8_t k_{role}_{ppi}_bits[] = {{")
            out += ["  " + ",".join(map(str, bits[i:i + 32])) + "," for i in range(0, len(bits), 32)] + ["};"]
            out.append(f"static const Font k_{role}_{ppi} = "
                       f"{{k_{role}_{ppi}_glyphs, k_{role}_{ppi}_bits, {len(glyphs)}, {ascent}, {line}}};\n")
            note = f", ridotto al {scale:.0%}" if scale < 1 else ""
            note += f", senza {' '.join(absent)}" if absent else ""
            print(f"{folder.name} {ppi} ppi {role}: {size} px{note}")
        print(f"{folder.name} {ppi} ppi: {total / 1024:.1f} KB")
    out.append("static const FontSet kSets[] = {")
    out += [f"    {{{ppi}, " + ", ".join(f"&k_{role[0]}_{ppi}" for role in ROLES) + "}," for ppi in ppis]
    out.append("};\n\nconst FontSet &fonts_for(int ppi) {\n  const FontSet *best = kSets;\n  for (const FontSet &set : kSets)\n"
               "    if ((set.ppi > ppi ? set.ppi - ppi : ppi - set.ppi) < (best->ppi > ppi ? best->ppi - ppi : ppi - best->ppi))\n"
               "      best = &set;\n  return *best;\n}\n\n} // namespace pf\n")
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--font", default="ubuntu")
    parser.add_argument("--ppi", type=int, action="append", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    folder = HERE.parent / "fonts" / args.font
    if not folder.is_dir():
        folder = Path(args.font).expanduser().resolve()
    if not folder.is_dir():
        known = ", ".join(sorted(p.name for p in (HERE.parent / "fonts").iterdir() if p.is_dir()))
        sys.exit(f"Font '{args.font}' non trovato. Disponibili: {known}, oppure il percorso di una cartella")
    content = generate(folder, sorted(set(args.ppi)))
    args.output.mkdir(parents=True, exist_ok=True)
    target = args.output / "pf_fonts.cpp"
    if not target.exists() or target.read_text("utf-8") != content:
        target.write_text(content, "utf-8")


if __name__ == "__main__":
    main()
