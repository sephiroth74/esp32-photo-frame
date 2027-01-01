#!/usr/bin/env python3
"""End-to-end test of the command line tool, with photos generated on the fly. Usage: test_cli.py PROGRAM"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

from PIL import Image, ImageOps

PROGRAM = sys.argv[1]
DATA = Path(__file__).resolve().parents[2] / "core/tests/data"
RED, GREEN, BLUE, YELLOW, WHITE = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (255, 255, 255)
failures = 0


def check(ok, message):
    global failures
    if not ok:
        failures += 1
        print("  FAILED", message)


def run(*args, code=0):
    result = subprocess.run([PROGRAM, *map(str, args)], capture_output=True, text=True, timeout=60)
    check(result.returncode == code, f"{args}: exit code {result.returncode} instead of {code}\n{result.stdout}{result.stderr}")
    return result


def quadrants(w, h):
    """Red at the top left, green on the right, blue and yellow below."""
    image = Image.new("RGB", (w, h))
    for color, box in ((RED, (0, 0)), (GREEN, (w // 2, 0)), (BLUE, (0, h // 2)), (YELLOW, (w // 2, h // 2))):
        image.paste(color, (*box, box[0] + w // 2, box[1] + h // 2))
    return image


def average(image, x, y, size=16):
    """Average color around a point, in fractions of the image."""
    cx, cy = int(image.width * x), int(image.height * y)
    pixels = image.convert("RGB").crop((cx - size, cy - size, cx + size, cy + size)).resize((1, 1), Image.BOX)
    return pixels.getpixel((0, 0))


def close(a, b):
    return all(abs(x - y) < 60 for x, y in zip(a, b))


def is_quadrants(image, top=0.0, bottom=1.0):
    span = bottom - top
    return all(close(average(image, x, top + span * y), color)
               for color, x, y in ((RED, .2, .2), (GREEN, .8, .2), (BLUE, .2, .8), (YELLOW, .8, .8)))


def version_1(image):
    """The file that the old tool made from an upright image with pure colors."""
    image = image.convert("RGB").transpose(Image.ROTATE_270)
    codes = {(0, 0, 0): 0x00, WHITE: 0xFF, YELLOW: 0xFC, RED: 0xE0, BLUE: 0x03, GREEN: 0x1C}
    header = struct.pack("<IBHHHBBI", 0x50465231, 1, 21, image.width, image.height, 1, 1, image.width * image.height)
    pixels = bytes(codes[image.getpixel((x, y))] for y in range(image.height) for x in range(image.width))
    return b"".join((header, struct.pack("<I", zlib.crc32(header)), pixels, struct.pack("<I", zlib.crc32(pixels))))


def upgrade(tmp):
    """Old files, with and without the date that the old tool drew on them."""
    card = tmp / "card"
    (card / "sea").mkdir(parents=True)
    (card / ".photoframe").mkdir()
    # Made with the same command: magick convert -background '#00000000' -fill white -font Arial.ttf -pointsize 20
    # -border 6x6 -bordercolor '#00000040' label:2023/11/13
    date = Image.open(Path(__file__).parent / "data/old-date.png").convert("RGBA")
    small_date = Image.open(Path(__file__).parent / "data/old-date-small.png").convert("RGBA")  # as it was before February 2026
    shades = Image.linear_gradient("L").resize((480, 800))
    backgrounds = {"white": Image.new("RGB", (480, 800), WHITE), "gray": Image.merge("RGB", (shades,) * 3),
                   "upside": Image.merge("RGB", (shades.transpose(Image.ROTATE_180),) * 3)}
    def with_date(image, text=date):
        image = image.copy()
        image.paste(text, (480 - 10 - text.width, 800 - 10 - text.height) if text is date else (480 - 119, 800 - 30), text)
        return image

    # In pairs the date of both photos is in a black box, spoiled: it can be recognised but not read.
    pair = backgrounds["gray"].copy()
    for bottom in (400, 800):
        pair.paste((0, 0, 0), (361, bottom - 30, 476, bottom - 4))
        for x in range(368, 470, 5):
            pair.paste(WHITE, (x, bottom - 24, x + 1, bottom - 20))
    files = {"combined_6c_IMG_20240613_103705_Blue Hill_0a1b2c3d": (pair, "IMG_20240613_103705, 2024-06-13 + Blue Hill, date already on it"),
             "combined_6c_Blue Hill_DSC_0856_0a1b2c3d": (backgrounds["gray"], "Blue Hill + DSC_0856\n")}
    for name, image in backgrounds.items():
        files[f"IMG_20240708_{name}"] = image, f"IMG_20240708_{name}, 2024-07-08\n"
        files[f"{name}_0a1b2c3d"] = with_date(image), f"{name}, 2023-11-13, date already on it"
        files[f"6c_{name}_0a1b2c3d__portrait"] = with_date(image, small_date), f"{name}, 2023-11-13, date already on it"
    images, expected = {}, {}
    for name, (image, known) in files.items():
        image.save(tmp / "image.png")
        run("convert", tmp / "image.png", "--output", tmp, "--preview", "yes", "--brightness", 1, "--contrast", 1, "--saturation", 1)
        file = card / "sea" / (name + ".pfr1")
        images[file], expected[file] = Image.open(tmp / "image.png").convert("RGB"), known
        file.write_bytes(version_1(images[file]))
        os.utime(file, (1700000000, 1700000000))
    hidden, other, damaged = card / ".photoframe" / "copy.pfr1", card / "sea" / "note.txt", card / "damaged.pfr1"
    hidden.write_bytes(file.read_bytes()), other.write_text("not a photo"), damaged.write_bytes(file.read_bytes()[:-9])
    kept = {one: one.read_bytes() for one in (file, hidden, other, damaged)}

    said = run("upgrade", card, "--write", "no", code=1).stdout
    for one, known in expected.items():
        check(f"{one.name}: {known}" in said, f"what it would do: {known} is not in {said}")
    check(all(one.read_bytes() == before for one, before in kept.items()), "--write no changed something")
    check("damaged.pfr1: incomplete file" in run("upgrade", card, code=1).stderr, "damaged file")
    del kept[file]
    check(all(one.read_bytes() == before for one, before in kept.items()), "only good photos change")
    check(sorted(p.name for p in (card / "sea").iterdir()) == sorted([*(f.name for f in images), "note.txt"]), "no other files")
    for file, image in images.items():
        known = run("validate", file).stdout
        check("version 2" in known and ("date already on it" in known) == ("already" in expected[file]), f"upgraded: {known}")
        run("preview", file, "--output", tmp / "again.png")
        check(Image.open(tmp / "again.png").convert("RGB").tobytes() == image.tobytes(), f"the image of {file.name} changed")
        check(file.stat().st_size < 384025 / 1.5 and file.stat().st_mtime == 1700000000, "size and date of the file")
        small = file.read_bytes()
        small = small[small.rindex(b"\xff\xd8\xff"):]
        (tmp / "small.jpg").write_bytes(small)
        size = ImageOps.exif_transpose(Image.open(tmp / "small.jpg")).size
        check(size[0] == 160 and abs(size[1] - 267) < 2, f"thumbnail {size}")
    check(run("upgrade", card / "sea").stdout.count("already up to date") == len(images), "nothing to do the second time")
    run("upgrade", file, "--drawn", "none")
    check("already on it" not in run("validate", file).stdout, "--drawn none")
    run("upgrade", file, "--drawn", "date")
    check("date already on it" in run("validate", file).stdout, "--drawn date")
    run("upgrade", file, "--drawn", "maybe", code=2)


def main(tmp):
    upgrade(tmp)
    photos, out = tmp / "test photos", tmp / "ready"
    photos.mkdir()

    # EXIF orientation: the photo must be upright in all eight cases.
    stored = {1: None, 2: Image.FLIP_LEFT_RIGHT, 3: Image.ROTATE_180, 4: Image.FLIP_TOP_BOTTOM,
              5: Image.TRANSPOSE, 6: Image.ROTATE_90, 7: Image.TRANSVERSE, 8: Image.ROTATE_270}
    for orientation, how in stored.items():
        image = quadrants(480, 800)
        image = image.transpose(how) if how is not None else image
        exif = Image.Exif()
        exif[0x0112] = orientation
        image.save(photos / f"exif{orientation}.jpg", quality=95, exif=exif)
    for direction in ("portrait", "landscape"):
        run("convert", photos, "--output", out, "--orientation", direction, "--opposite", "crop", "--preview", "yes")
        for orientation in stored:
            image = Image.open(out / f"exif{orientation}.png")
            check(image.size == ((480, 800) if direction == "portrait" else (800, 480)), f"size {image.size}")
            check(is_quadrants(image), f"EXIF {orientation} {direction}")
    check(len(list(out.glob("*.pfr1"))) == 8 and not list(out.glob("*.tmp")), "produced files")
    run("validate", *out.glob("*.pfr1"))
    shutil.rmtree(photos), shutil.rmtree(out)

    # Pairs: two landscape photos together, the third one alone and whole, the portrait one by itself.
    photos.mkdir()
    for name in ("a", "b", "café night"):
        exif = Image.Exif()
        if name != "b":
            exif.get_ifd(0x8769)[0x9003] = "2025:08:14 10:20:30"
        quadrants(1200, 900).save(photos / f"{name}.jpg", quality=95, exif=exif)
    quadrants(480, 800).save(photos / "c.png")
    (photos / "below").mkdir()
    quadrants(480, 800).save(photos / "below" / "c.jpg", quality=95, progressive=True)  # same name, progressive JPEG
    (photos / "note.txt").write_text("not a photo")
    run("convert", photos, "--output", out, "--preview", "yes", "--jobs", 3)
    names = sorted(p.stem for p in out.glob("*.pfr1"))
    check(names == sorted(["a+b", "café night", "c", "c-2"]), f"names: {names}")
    known = run("validate", out / "a+b.pfr1", out / "café night.pfr1", out / "c-2.pfr1").stdout
    for text in ("from a.jpg 2025-08-14 and b.jpg\n", "from café night.jpg 2025-08-14\n", "from c."):
        check(text in known, f"original names and dates: {text!r} not in {known}")
    pair = Image.open(out / "a+b.png")
    check(is_quadrants(pair, 0, .49) and is_quadrants(pair, .51, 1), "pair")
    check(average(pair, .3, .5, 3) == WHITE, "white gap in the pair")
    whole = Image.open(out / "café night.png")
    check(average(whole, .5, .1) == WHITE and average(whole, .5, .9) == WHITE and is_quadrants(whole, .275, .725), "whole photo")
    check(is_quadrants(Image.open(out / "c-2.png")), "progressive JPEG")

    # Different panels, files that only suit their own panel.
    for panel, size in (("GDEB0709E01", (1200, 1600)), ("GDEY075T7", (480, 800))):
        run("convert", photos / "c.png", "--output", tmp / panel, "--panel", panel, "--preview", "yes")
        check(Image.open(tmp / panel / "c.png").size == size, panel)
        check(panel in run("validate", tmp / panel / "c.pfr1").stdout, f"validate recognises {panel}")
    colors = Image.open(tmp / "GDEY075T7" / "c.png").getcolors()
    check({c for _, c in colors} <= {(0, 0, 0), WHITE}, "black and white only")

    # Transparency: white like paper.
    Image.new("RGBA", (480, 800), (0, 0, 0, 0)).save(photos / "empty.png")
    run("convert", photos / "empty.png", "--output", out, "--preview", "yes")
    check(Image.open(out / "empty.png").getcolors() == [(480 * 800, WHITE)], "transparency")

    # HEIC, where the system can read it.
    if shutil.which("sips") and subprocess.run(["sips", "-s", "format", "heic", photos / "c.png", "--out", photos / "iphone.heic"],
                                               capture_output=True).returncode == 0:
        result = subprocess.run([PROGRAM, "convert", photos / "iphone.heic", "--output", out, "--preview", "yes"], capture_output=True)
        if result.returncode == 0:
            check(is_quadrants(Image.open(out / "iphone.png")), "HEIC")
            print("  HEIC tested")

    # Errors: good photos are converted anyway, the exit code reports the problem.
    good = (photos / "a.jpg").read_bytes()
    (photos / "damaged.jpg").write_bytes(b"\xff\xd8 nothing good")
    (photos / "fake.png").write_text("text")
    shutil.rmtree(out)
    result = run("convert", photos / "damaged.jpg", photos / "fake.png", photos / "missing.jpg", photos / "c.png", "--output", out, code=1)
    check((out / "c.pfr1").exists() and result.stderr.count("Skipped") == 3, f"errors: {result.stderr}")
    check((photos / "a.jpg").read_bytes() == good, "the original does not change")
    for wrong in (["--colors", "many"], ["--dither", "x"], ["--panel", "x"], ["--strength", "abc"], ["--strength", "9"], ["--opposite", "x"]):
        run("convert", photos / "c.png", "--output", out, *wrong, code=2)
    run("convert", photos / "c.png", code=2)
    run("nonexistent", code=2)
    check("Usage:" in run("convert", "--help").stdout, "help")

    # validate and preview, with version 1 too.
    old = DATA / "default-v1.pfr1"
    check("version 1" in run("validate", old).stdout, "version 1")
    run("preview", old, "--output", tmp / "old.png")
    check(Image.open(tmp / "old.png").size in ((800, 480), (480, 800)), "version 1 preview")
    data = bytearray((out / "c.pfr1").read_bytes())
    for name, content in (("cut", data[:-100]), ("damaged", data[:5000] + b"\x00\x11" + data[5002:]), ("empty", b"")):
        (tmp / f"{name}.pfr1").write_bytes(content)
    result = run("validate", *(tmp / f"{n}.pfr1" for n in ("cut", "damaged", "empty")), out / "c.pfr1", code=1)
    check(result.stdout.count(": ok") == 1, f"validate: {result.stdout}")


with tempfile.TemporaryDirectory() as folder:
    main(Path(folder))
print("command line:", "all good" if not failures else f"{failures} checks failed")
sys.exit(bool(failures))
