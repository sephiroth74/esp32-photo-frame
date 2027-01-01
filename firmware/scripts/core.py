"""Adds the engine to the build: core/src, plus what is generated for the chosen hardware, language and font, and the web pages."""
import json
import re
import subprocess
import sys
from pathlib import Path

Import("env")  # noqa: F821 (provided by PlatformIO)

ROOT = Path(env.subst("$PROJECT_DIR")).resolve().parent
CORE = ROOT / "core"
GENERATED = Path(env.subst("$BUILD_DIR")) / "generated"


def panel_ppi(panel):
    rows = dict(re.findall(r'\{"(\w+)", .*?, \d+, \d+, (\d+), ', (CORE / "src/panel.cpp").read_text("utf-8")))
    if panel not in rows:
        sys.exit(f"{hardware.name}: unknown panel {panel}. Available: {', '.join(rows)}")
    return rows[panel]


def generate(*args):
    if subprocess.run([sys.executable, *map(str, args)]).returncode:
        env.Exit(1)


hardware = Path(env.subst("$PROJECT_DIR")) / "boards" / (env.GetProjectOption("custom_hardware") + ".json")
octal = ["--octal-psram"] if env.BoardConfig().get("build.arduino.memory_type", "").endswith("opi") else []
generate(ROOT / "firmware/scripts/hardware.py", hardware, "--output", GENERATED, *octal)
panel = json.loads(hardware.read_text("utf-8"))["display"]["panel"]
if subprocess.run([sys.executable, "-c", "import PIL"], capture_output=True).returncode:
    generate("-m", "pip", "install", "pillow")
generate(ROOT / "i18n/generate.py", "--cpp", GENERATED, "--locale", env.GetProjectOption("custom_locale"))
generate(ROOT / "web/build.py", "--header", GENERATED / "page.h")
generate(CORE / "tools/gen_fonts.py", "--font", env.GetProjectOption("custom_font"), "--ppi", panel_ppi(panel), "--output", GENERATED)

env.Append(CPPPATH=[str(CORE / "include"), str(CORE / "src"), str(CORE / "third_party"), str(GENERATED)],
           CPPDEFINES=[f"PANEL_{panel}", ("PF_PANEL", env.StringifyMacro(panel))])
for name, folder in (("core", CORE / "src"), ("qrcodegen", CORE / "third_party/qrcodegen"), ("generated", GENERATED)):
    env.BuildSources(str(Path("$BUILD_DIR") / "engine" / name), str(folder), "+<*.c> +<*.cpp> +<**/*.cpp>")
