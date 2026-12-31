"""Adds the engine to the build: core/src, plus the texts and fonts generated for the chosen language, font and panel."""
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
        sys.exit(f"custom_panel = {panel}: unknown panel. Available: {', '.join(rows)}")
    return rows[panel]


def generate(*args):
    if subprocess.run([sys.executable, *map(str, args)]).returncode:
        env.Exit(1)


panel = env.GetProjectOption("custom_panel")
if subprocess.run([sys.executable, "-c", "import PIL"], capture_output=True).returncode:
    generate("-m", "pip", "install", "pillow")
generate(ROOT / "i18n/generate.py", "--cpp", GENERATED, "--locale", env.GetProjectOption("custom_locale"))
generate(CORE / "tools/gen_fonts.py", "--font", env.GetProjectOption("custom_font"), "--ppi", panel_ppi(panel), "--output", GENERATED)

env.Append(CPPPATH=[str(CORE / "include"), str(CORE / "src"), str(CORE / "third_party"), str(GENERATED)],
           CPPDEFINES=[f"PANEL_{panel}", ("PF_PANEL", env.StringifyMacro(panel))])
for name, folder in (("core", CORE / "src"), ("qrcodegen", CORE / "third_party/qrcodegen"), ("generated", GENERATED)):
    env.BuildSources(str(Path("$BUILD_DIR") / "engine" / name), str(folder), "+<*.c> +<*.cpp> +<**/*.cpp>")
