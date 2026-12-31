"""Makes a 12 MP JPEG of about 3 MB, as a phone would take it, to embed in the benchmark."""
import subprocess
import sys
from pathlib import Path

Import("env")  # noqa: F821 (provided by PlatformIO)

# In a separate process: only that one sees the Pillow installed by scripts/core.py.
RESIZE = """
import sys
from PIL import Image
Image.MAX_IMAGE_PIXELS = None
Image.open(sys.argv[1]).convert("RGB").resize((4000, 3000), Image.LANCZOS).save(sys.argv[2], "JPEG", quality=98)
"""

source = (Path(env.subst("$PROJECT_DIR")) / env.GetProjectOption("custom_bench_photo")).resolve()
target = Path(env.subst("$BUILD_DIR")) / "photo.jpg"
if not target.exists() or target.stat().st_mtime < source.stat().st_mtime:
    target.parent.mkdir(parents=True, exist_ok=True)
    if subprocess.run([sys.executable, "-c", RESIZE, str(source), str(target)]).returncode:
        env.Exit(1)
print(f"Benchmark photo: {target.stat().st_size / 1e6:.1f} MB")
env.Append(CPPDEFINES=[("BENCH_PHOTO", env.StringifyMacro(str(target)))])
