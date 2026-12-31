#!/usr/bin/env python3
"""Prova dall'inizio alla fine della riga di comando, con foto generate al momento. Uso: test_cli.py PROGRAMMA"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

PROGRAM = sys.argv[1]
DATA = Path(__file__).resolve().parents[2] / "core/tests/data"
RED, GREEN, BLUE, YELLOW, WHITE = (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (255, 255, 255)
failures = 0


def check(ok, message):
    global failures
    if not ok:
        failures += 1
        print("  FALLITO", message)


def run(*args, code=0):
    result = subprocess.run([PROGRAM, *map(str, args)], capture_output=True, text=True, timeout=60)
    check(result.returncode == code, f"{args}: codice {result.returncode} invece di {code}\n{result.stdout}{result.stderr}")
    return result


def quadrants(w, h):
    """Rosso in alto a sinistra, verde a destra, blu e giallo sotto."""
    image = Image.new("RGB", (w, h))
    for color, box in ((RED, (0, 0)), (GREEN, (w // 2, 0)), (BLUE, (0, h // 2)), (YELLOW, (w // 2, h // 2))):
        image.paste(color, (*box, box[0] + w // 2, box[1] + h // 2))
    return image


def average(image, x, y, size=16):
    """Colore medio intorno a un punto, in frazioni dell'immagine."""
    cx, cy = int(image.width * x), int(image.height * y)
    pixels = image.convert("RGB").crop((cx - size, cy - size, cx + size, cy + size)).resize((1, 1), Image.BOX)
    return pixels.getpixel((0, 0))


def close(a, b):
    return all(abs(x - y) < 60 for x, y in zip(a, b))


def is_quadrants(image, top=0.0, bottom=1.0):
    span = bottom - top
    return all(close(average(image, x, top + span * y), color)
               for color, x, y in ((RED, .2, .2), (GREEN, .8, .2), (BLUE, .2, .8), (YELLOW, .8, .8)))


def main(tmp):
    photos, out = tmp / "foto di prova", tmp / "pronte"
    photos.mkdir()

    # Orientamento EXIF: la foto dev'essere dritta in tutti gli otto casi.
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
            check(image.size == ((480, 800) if direction == "portrait" else (800, 480)), f"dimensioni {image.size}")
            check(is_quadrants(image), f"EXIF {orientation} {direction}")
    check(len(list(out.glob("*.pfr1"))) == 8 and not list(out.glob("*.tmp")), "file prodotti")
    run("validate", *out.glob("*.pfr1"))
    shutil.rmtree(photos), shutil.rmtree(out)

    # Coppie: due orizzontali insieme, la terza da sola e intera, la verticale per conto suo.
    photos.mkdir()
    for name in ("a", "b", "è notte"):
        quadrants(1200, 900).save(photos / f"{name}.jpg", quality=95)
    quadrants(480, 800).save(photos / "c.png")
    (photos / "sotto").mkdir()
    quadrants(480, 800).save(photos / "sotto" / "c.jpg", quality=95, progressive=True)  # stesso nome, JPEG progressivo
    (photos / "note.txt").write_text("non è una foto")
    run("convert", photos, "--output", out, "--preview", "yes", "--jobs", 3)
    names = sorted(p.stem for p in out.glob("*.pfr1"))
    check(names == sorted(["a+b", "è notte", "c", "c-2"]), f"nomi: {names}")
    pair = Image.open(out / "a+b.png")
    check(is_quadrants(pair, 0, .49) and is_quadrants(pair, .51, 1), "coppia")
    check(average(pair, .3, .5, 3) == WHITE, "spazio bianco nella coppia")
    whole = Image.open(out / "è notte.png")
    check(average(whole, .5, .1) == WHITE and average(whole, .5, .9) == WHITE and is_quadrants(whole, .275, .725), "foto intera")
    check(is_quadrants(Image.open(out / "c-2.png")), "JPEG progressivo")

    # Pannelli diversi, file adatti solo al loro pannello.
    for panel, size in (("GDEB0709E01", (1200, 1600)), ("GDEY075T7", (480, 800))):
        run("convert", photos / "c.png", "--output", tmp / panel, "--panel", panel, "--preview", "yes")
        check(Image.open(tmp / panel / "c.png").size == size, panel)
        check(panel in run("validate", tmp / panel / "c.pfr1").stdout, f"validate riconosce {panel}")
    colors = Image.open(tmp / "GDEY075T7" / "c.png").getcolors()
    check({c for _, c in colors} <= {(0, 0, 0), WHITE}, "solo bianco e nero")

    # Trasparenza: bianca come la carta.
    Image.new("RGBA", (480, 800), (0, 0, 0, 0)).save(photos / "vuota.png")
    run("convert", photos / "vuota.png", "--output", out, "--preview", "yes")
    check(Image.open(out / "vuota.png").getcolors() == [(480 * 800, WHITE)], "trasparenza")

    # HEIC, dove il sistema lo sa leggere.
    if shutil.which("sips") and subprocess.run(["sips", "-s", "format", "heic", photos / "c.png", "--out", photos / "iphone.heic"],
                                               capture_output=True).returncode == 0:
        result = subprocess.run([PROGRAM, "convert", photos / "iphone.heic", "--output", out, "--preview", "yes"], capture_output=True)
        if result.returncode == 0:
            check(is_quadrants(Image.open(out / "iphone.png")), "HEIC")
            print("  HEIC provato")

    # Errori: le foto buone si convertono lo stesso, il codice di uscita lo segnala.
    good = (photos / "a.jpg").read_bytes()
    (photos / "rovinata.jpg").write_bytes(b"\xff\xd8 niente di buono")
    (photos / "finta.png").write_text("testo")
    shutil.rmtree(out)
    result = run("convert", photos / "rovinata.jpg", photos / "finta.png", photos / "assente.jpg", photos / "c.png", "--output", out, code=1)
    check((out / "c.pfr1").exists() and result.stderr.count("Saltata") == 3, f"errori: {result.stderr}")
    check((photos / "a.jpg").read_bytes() == good, "l'originale non cambia")
    for wrong in (["--colori", "molti"], ["--dither", "x"], ["--panel", "x"], ["--strength", "abc"], ["--strength", "9"], ["--opposite", "x"]):
        run("convert", photos / "c.png", "--output", out, *wrong, code=2)
    run("convert", photos / "c.png", code=2)
    run("inesistente", code=2)
    check("Uso:" in run("convert", "--help").stdout, "aiuto")

    # validate e preview, anche con la versione 1.
    old = DATA / "default-v1.pfr1"
    check("versione 1" in run("validate", old).stdout, "versione 1")
    run("preview", old, "--output", tmp / "old.png")
    check(Image.open(tmp / "old.png").size in ((800, 480), (480, 800)), "anteprima versione 1")
    data = bytearray((out / "c.pfr1").read_bytes())
    for name, content in (("tagliato", data[:-100]), ("rovinato", data[:5000] + b"\x00\x11" + data[5002:]), ("vuoto", b"")):
        (tmp / f"{name}.pfr1").write_bytes(content)
    result = run("validate", *(tmp / f"{n}.pfr1" for n in ("tagliato", "rovinato", "vuoto")), out / "c.pfr1", code=1)
    check(result.stdout.count("va bene") == 1, f"validate: {result.stdout}")


with tempfile.TemporaryDirectory() as folder:
    main(Path(folder))
print("riga di comando:", "tutto bene" if not failures else f"{failures} controlli falliti")
sys.exit(bool(failures))
