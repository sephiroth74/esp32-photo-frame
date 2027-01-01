"""Makes the small pictures in core/tests/data/png, and prints the table for test_png.cpp: the CRC32 of the pixels they must give.

The files are written here byte by byte, to use every part of the format. Pillow reads them again, as a second opinion.

Usage: python3 png.py   (it needs Pillow)
"""
import struct
import zlib
from pathlib import Path

from PIL import Image

folder = Path(__file__).parent.parent / "data" / "png"
folder.mkdir(exist_ok=True)
W, H = 97, 61
GRAY, RGB, PALETTE, GRAY_ALPHA, RGBA = 0, 2, 3, 4, 6
CHANNELS = {GRAY: 1, RGB: 3, PALETTE: 1, GRAY_ALPHA: 2, RGBA: 4}


def color(x, y):
    """Shades above, a pattern with sharp edges below."""
    if y < H // 2:
        return x * 255 // (W - 1), y * 510 // (H - 1), 255 - x * 2
    v = (x * 7 ^ y * 13) & 255
    return v, 255 - v, v * 3 & 255


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def paeth(a, b, c):
    p = a + b - c
    return min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]


def filtered(rows, pixel, kinds):
    out, above = bytearray(), bytes(len(rows[0]))
    for y, row in enumerate(rows):
        kind = kinds[y % len(kinds)]
        out.append(kind)
        for i, value in enumerate(row):
            a, b, c = row[i - pixel] if i >= pixel else 0, above[i], above[i - pixel] if i >= pixel else 0
            out.append((value - (0, a, b, (a + b) // 2, paeth(a, b, c))[kind]) & 255)
        above = row
    return bytes(out)


def pack(values, depth):
    if depth == 16:
        return struct.pack(f">{len(values)}H", *values)
    bits = "".join(format(v, f"0{depth}b") for v in values)
    return bytes(int(bits[i:i + 8].ljust(8, "0"), 2) for i in range(0, len(bits), 8))


def on_white(value, alpha):
    return (value * alpha + 255 * (255 - alpha) + 127) // 255


def write(name, kind, depth, sample, rgb, extra=b"", kinds=(0, 1, 2, 3, 4), level=9, strategy=zlib.Z_DEFAULT_STRATEGY, window=15,
          part=None, exact=True):
    """sample(x, y): the values in the file. rgb(x, y): the color expected, on white."""
    rows = [pack([v for x in range(W) for v in sample(x, y)], depth) for y in range(H)]
    packer = zlib.compressobj(level, zlib.DEFLATED, window, 9, strategy)
    data = packer.compress(filtered(rows, max(1, CHANNELS[kind] * depth // 8), kinds)) + packer.flush()
    part = part or len(data)
    file = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, depth, kind, 0, 0, 0)) + chunk(b"tEXt", b"Comment\0Hi")
    file += extra + b"".join(chunk(b"IDAT", data[i:i + part]) for i in range(0, len(data), part)) + chunk(b"IEND", b"")
    path = folder / f"{name}.png"
    path.write_bytes(file)
    expected = bytes(v for y in range(H) for x in range(W) for v in rgb(x, y))
    if exact:  # Pillow gets the transparent color wrong if it is not written in 8 bits
        pixels = Image.open(path).convert("RGBA").tobytes()
        seen = bytes(on_white(pixels[i + k], pixels[i + 3]) for i in range(0, len(pixels), 4) for k in range(3))
        assert seen == expected, name
    print(f'      {{"{name}", 0x{zlib.crc32(expected):08X}}},')


def gray(x, y):
    return sum(color(x, y)) // 3


def alpha(x, y):
    return 0 if x < 20 else 255 if x > 70 else (x - 20) * 5


def shaded(x, y):
    return tuple(on_white(v, alpha(x, y)) for v in color(x, y))


def same(v):
    return v, v, v


write("gray-1", GRAY, 1, lambda x, y: [gray(x, y) >> 7], lambda x, y: same((gray(x, y) >> 7) * 255))
write("gray-2", GRAY, 2, lambda x, y: [gray(x, y) >> 6], lambda x, y: same((gray(x, y) >> 6) * 85))
write("gray-4-key", GRAY, 4, lambda x, y: [gray(x, y) >> 4],
      lambda x, y: same(255 if gray(x, y) >> 4 == 7 else (gray(x, y) >> 4) * 17), chunk(b"tRNS", b"\0\x07"), exact=False)
write("gray-8", GRAY, 8, lambda x, y: [gray(x, y)], lambda x, y: same(gray(x, y)), strategy=zlib.Z_HUFFMAN_ONLY)
write("gray-16-key", GRAY, 16, lambda x, y: [gray(x, y) * 256 + (x & 1)],
      lambda x, y: same(255 if gray(x, y) == 90 and x & 1 else gray(x, y)), chunk(b"tRNS", b"\x5A\x01"), exact=False)
write("gray-alpha-8", GRAY_ALPHA, 8, lambda x, y: [gray(x, y), alpha(x, y)], lambda x, y: same(on_white(gray(x, y), alpha(x, y))))
write("gray-alpha-16", GRAY_ALPHA, 16, lambda x, y: [gray(x, y) * 257, alpha(x, y) * 257],
      lambda x, y: same(on_white(gray(x, y), alpha(x, y))), exact=False)
write("rgb-8", RGB, 8, lambda x, y: color(x, y), color, strategy=zlib.Z_FIXED)
write("rgb-8-stored", RGB, 8, lambda x, y: color(x, y), color, level=0, part=1000)
write("rgb-8-paeth", RGB, 8, lambda x, y: color(x, y), color, kinds=(4,), window=9, part=7)
write("rgb-8-key", RGB, 8, lambda x, y: color(x, y), lambda x, y: (255, 255, 255) if color(x, y) == color(40, 50) else color(x, y),
      chunk(b"tRNS", struct.pack(">3H", *color(40, 50))))
turned = b"MM\0*\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0\x06\0\0\0\0\0\0"
write("rgb-16", RGB, 16, lambda x, y: [v * 256 + 7 for v in color(x, y)], color, chunk(b"eXIf", turned), exact=False)
write("rgba-8", RGBA, 8, lambda x, y: (*color(x, y), alpha(x, y)), shaded)
write("rgba-16", RGBA, 16, lambda x, y: [v * 257 for v in (*color(x, y), alpha(x, y))], shaded, level=1, exact=False)
for depth in (1, 2, 4, 8):
    n = 1 << depth
    table = [(i * 255 // (n - 1), 255 - i * 255 // (n - 1), i * 91 & 255) for i in range(n)]
    clear = [255 - i * 40 for i in range(min(n, 5))]  # the others are opaque
    opacity = clear + [255] * (n - len(clear))
    write(f"palette-{depth}", PALETTE, depth, lambda x, y: [gray(x, y) >> (8 - depth)],
          lambda x, y: tuple(on_white(v, opacity[gray(x, y) >> (8 - depth)]) for v in table[gray(x, y) >> (8 - depth)]),
          chunk(b"PLTE", bytes(v for entry in table for v in entry)) + chunk(b"tRNS", bytes(clear)))

interlaced = (folder / "rgb-8.png").read_bytes()
header = bytearray(interlaced[16:29])
header[12] = 1
(folder / "interlaced.png").write_bytes(interlaced[:8] + chunk(b"IHDR", bytes(header)) + interlaced[33:])
