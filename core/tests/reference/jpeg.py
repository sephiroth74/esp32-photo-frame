"""Makes the small photos in core/tests/data/jpeg, and next to each one the pixels that libjpeg reads in it.

Usage: python3 jpeg.py   (it needs Pillow)
"""
from pathlib import Path

from PIL import Image, ImageDraw

folder = Path(__file__).parent.parent / "data" / "jpeg"
folder.mkdir(exist_ok=True)

# Shades, sharp edges and thin lines. The size is not a multiple of 8.
W, H, BIG = 97, 61, 4
picture = Image.new("RGB", (W * BIG, H * BIG))
for y in range(H * BIG):
    for x in range(W * BIG):
        picture.putpixel((x, y), (x * 255 // (W * BIG), y * 255 // (H * BIG), 255 - x * 200 // (W * BIG)))
draw = ImageDraw.Draw(picture)
draw.ellipse((40, 30, 180, 170), fill=(230, 60, 40))
draw.rectangle((220, 90, 330, 220), fill=(250, 240, 90), outline=(20, 20, 20), width=6)
for i in range(6):
    draw.line((200, 10 + i * 12, 380, 40 + i * 12), fill=(255, 255, 255) if i % 2 else (0, 0, 0), width=4)
picture = picture.resize((W, H), Image.LANCZOS)

turned = Image.Exif()
turned[0x0112] = 6
photos = {
    "full-color": (picture, {"subsampling": 0, "exif": turned}),
    "half-width-color": (picture, {"subsampling": 1}),
    "half-color": (picture, {"subsampling": 2, "restart_marker_blocks": 5}),
    "gray": (picture.convert("L"), {}),
    "rgb": (picture, {"keep_rgb": True, "subsampling": 0}),
}
for name, (image, options) in photos.items():
    path = folder / f"{name}.jpg"
    image.save(path, progressive=True, quality=88, **options)
    path.with_suffix(".rgb").write_bytes(Image.open(path).convert("RGB").tobytes())
picture.save(folder / "not-progressive.jpg", quality=60)
